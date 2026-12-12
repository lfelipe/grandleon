# SPDX-License-Identifier: MIT
extends Control

const InventoryEditor = preload("res://scripts/creator/inventory_editor.gd")
const StartingStatsEditor = preload("res://scripts/creator/starting_stats_editor.gd")
const RoleMatchupsEditor = preload("res://scripts/creator/role_matchups_editor.gd")
const ProjectLibrary = preload("res://scripts/creator/project_library.gd")
const CreatorShell = preload("res://scripts/creator/creator_shell.gd")
const CampaignReadiness = preload("res://scripts/creator/campaign_readiness.gd")
const GraphicsProfiles = preload("res://scripts/graphics_profiles.gd")
const CampaignRoster = preload("res://scripts/creator/campaign_roster.gd")
const ArtLibrary = preload("res://scripts/art_library.gd")
const ProjectContentDependencyIndex = preload(
	"res://scripts/creator/project_content_dependency_index.gd"
)
const HISTORY_LIMIT := 64
const HERO_MODIFIERS := [
	{"key": "health"},
	{"key": "strength"},
	{"key": "defense"},
	{"key": "resistance"},
	{"key": "movement"},
	{"key": "magic"},
	{"key": "rangeBonus"},
]
const ROLE_STATS := [
	{"key": "health", "minimum": 1, "maximum": 32767},
	{"key": "movement", "minimum": 0, "maximum": 255},
	{"key": "actionPoints", "minimum": 1, "maximum": 255},
	{"key": "strength", "minimum": 0, "maximum": 16383},
	{"key": "magic", "minimum": 0, "maximum": 16383},
	{"key": "defense", "minimum": 0, "maximum": 16383},
	{"key": "resistance", "minimum": 0, "maximum": 16383},
	{"key": "skill", "minimum": 0, "maximum": 32767},
	{"key": "luck", "minimum": 0, "maximum": 32767},
	{"key": "evasion", "minimum": 0, "maximum": 32767},
	{"key": "speed", "minimum": 1, "maximum": 255},
]
const GROWTH_STATS := [
	{"key": "health"},
	{"key": "strength"},
	{"key": "defense"},
	{"key": "resistance"},
	{"key": "movement"},
	{"key": "actionPoints"},
	{"key": "skill"},
	{"key": "luck"},
	{"key": "evasion"},
	{"key": "magic"},
]

var library
var compiler
var art
var project_id := ""
var source := ""
var saved_source := ""
var project: Dictionary = {}
var campaigns: Array = []
var members: Array[Dictionary] = []
var campaign_index := 0
var member_index := 0
var dirty := false
var form_dirty := false
var refreshing := false
var undo_stack: Array[String] = []
var redo_stack: Array[String] = []
var discard_armed_until := 0

var title_label: Label
var campaign_select: OptionButton
var member_filter: LineEdit
var member_select: OptionButton
var empty_label: Label
var editor_column: VBoxContainer
var name_input: LineEdit
var player_nameable_toggle: CheckButton
var role_icon: TextureRect
var role_label: Label
var join_label: Label
var customize_button: Button
var role_button: Button
var portrait: TextureRect
var preview_label: Label
var status_label: Label
var save_button: Button
var undo_button: Button
var redo_button: Button
var play_button: Button
var preview_player_select: OptionButton
var add_button: Button
var more_layer: Control
var more_gear_button: Button
var more_projects_button: Button
var add_layer: Control
var add_name: LineEdit
var add_role: OptionButton
var add_join: OptionButton
var create_button: Button
var new_role_button: Button
var new_role_layer: Control
var new_role_name: LineEdit
var new_role_template: OptionButton
var new_role_create_button: Button
var guide_layer: Control
var guide_name: LineEdit
var guide_role_name: LineEdit
var guide_template: OptionButton
var guide_style: OptionButton
var guide_figure: OptionButton
var guide_side: OptionButton
var guide_weapon: OptionButton
var guide_join: OptionButton
var guide_create_button: Button
var guide_rng := RandomNumberGenerator.new()
var guide_affinities: MenuButton
var guide_affinity_ids: Array = []
var guide_defeat: OptionButton
var guide_kit_label: Label
var guide_feedback_label: Label
var rules_layer: Control
var rules_affinities: MenuButton
var rules_weapons: MenuButton
var rules_personal_capacity: CheckButton
var rules_capacity: SpinBox
var rules_starting_level: SpinBox
var rules_fixed_stats: CheckButton
var rules_capacity_buttons: Array[Button] = []
var rules_capacity_summary: Label
var rules_enable_inventory: Button
var rules_inventory_help: Label
var rules_personal_affinities: CheckButton
var rules_personal_kit: CheckButton
var rules_defeat: OptionButton
var rules_affinity_ids: Array = []
var rules_weapon_ids: Array = []
var rules_kit_label: Label
var rules_feedback_label: Label
var rules_apply_button: Button
var modifier_layer: Control
var modifier_role_label: Label
var modifier_value_labels: Dictionary = {}
var first_modifier_button: Button
var modifier_done_button: Button
var supplies_button: Button
var supply_layer: Control
var supply_timing: OptionButton
var supply_kind: OptionButton
var supply_asset: OptionButton
var supply_value_label: Label
var supply_minus_button: Button
var supply_plus_button: Button
var loadout_button: Button
var loadout_layer: Control
var loadout_role_label: Label
var loadout_kind: OptionButton
var loadout_asset: OptionButton
var loadout_summary_label: Label
var loadout_value_label: Label
var loadout_toggle_button: Button
var loadout_unit_type_id := ""
var role_layer: Control
var role_title_label: Label
var role_scope_label: Label
var role_side: OptionButton
var role_side_new_button: Button
var role_movement: OptionButton
var role_family: OptionButton
var role_family_toggle_button: Button
var role_behavior_button: Button
var inventory_editor: Control
var starting_stats_editor: Control
var starting_stats_button: Button
var role_matchups_editor: Control
var role_matchups_button: Button
var role_inventory_button: Button
var role_growth_button: Button
var role_detach_button: Button
var role_dependency_button: Button
var faction_dependency_button: Button
var role_stat_labels: Dictionary = {}
var role_stat_buttons: Array[Button] = []
var role_unit_type_id := ""
var role_refreshing := false
var side_layer: Control
var side_name: LineEdit
var side_colour: OptionButton
var growth_layer: Control
var growth_title_label: Label
var growth_starting_stats_button: Button
var growth_style: OptionButton
var growth_figure: OptionButton
var growth_drop: OptionButton
var growth_values: Dictionary = {}
var growth_drop_buttons: Array[Button] = []
var dependency_layer: Control
var dependency_kind_select: OptionButton
var dependency_heading: Label
var personal_button: Button
var all_roles_select: OptionButton
var tune_any_role_button: Button
var growth_archetype: OptionButton
var growth_preview: TextureRect
var clear_supplies_button: Button
var dependency_summary: Label
var dependency_uses: RichTextLabel
var dependency_delete_button: Button
var dependency_close_button: Button
var dependency_category := ""
var dependency_id := ""
var dependency_return_button: Button


func _ready() -> void:
	_fit_mobile_canvas()
	get_viewport().size_changed.connect(_fit_mobile_canvas)
	library = ProjectLibrary.new()
	compiler = ClassDB.instantiate("GrandleonProjectCompiler")
	art = ArtLibrary.new()
	art.configure_profile(GraphicsProfiles.new().profile(""))
	project_id = CreatorContext.project_id
	_build_interface()
	CreatorShell.install_nav_bar(self, "army", _navigate_to)
	_load_project()


func _navigate_to(destination_id: String) -> void:
	if not _commit_visible_member(false):
		return
	if dirty and not _save():
		return
	CreatorContext.member_id = str(_current_member().get("id", ""))
	CreatorShell.open_destination(self, destination_id, "res://army_editor.tscn")


func _unhandled_input(event: InputEvent) -> void:
	if CreatorShell.handle_shortcuts(self, event, {
		"save": _save,
		"undo": _undo,
		"redo": _redo,
	}):
		var viewport := get_viewport()
		if viewport != null: viewport.set_input_as_handled()
		return
	if event.is_action_pressed("ui_cancel"):
		var viewport := get_viewport()
		if inventory_editor != null and inventory_editor.visible:
			inventory_editor.close()
		elif starting_stats_editor != null and starting_stats_editor.visible:
			starting_stats_editor.close()
		elif role_matchups_editor != null and role_matchups_editor.visible:
			role_matchups_editor.close()
		elif dependency_layer != null and dependency_layer.visible:
			_close_dependency_review()
		elif rules_layer != null and rules_layer.visible:
			rules_layer.visible = false
			if personal_button != null and is_instance_valid(personal_button):
				personal_button.grab_focus()
		elif guide_layer != null and guide_layer.visible:
			_close_guided_character()
		elif new_role_layer.visible:
			_close_new_role()
		elif side_layer.visible:
			_close_new_side()
		elif growth_layer.visible:
			_close_growth()
		elif role_layer.visible:
			_close_role()
		elif loadout_layer.visible:
			_close_loadout()
		elif supply_layer.visible:
			_close_supplies()
		elif modifier_layer.visible:
			_close_modifiers()
		elif add_layer.visible:
			_close_add()
		elif more_layer.visible:
			_close_more()
		else:
			_request_maps()
		if viewport != null: viewport.set_input_as_handled()


func _load_project() -> void:
	if project_id.is_empty():
		_set_status(_t("army.error.no_project"), true)
		return
	var loaded: Dictionary = library.load_editor_source(project_id)
	if not loaded.ok:
		_set_status(_t("army.error.open", {"message": loaded.message}), true)
		return
	source = str(loaded.source)
	dirty = bool(loaded.get("draft_recovered", false))
	saved_source = str(loaded.get("base_source", source))
	if not _read_source():
		return
	title_label.text = _t("army.project_title", {
		"project": str(project.get("title", _t("army.fallback.untitled_game"))).to_upper(),
	})
	_refresh_campaigns(CreatorContext.member_id)
	_set_status(_t("army.status.ready"), false)
	if not CreatorContext.force_growth_target.is_empty():
		role_unit_type_id = str(CreatorContext.force_growth_target.get("role_id", ""))
		_open_growth()
		return
	var diagnostic_focus: Dictionary = CreatorContext.take_diagnostic_focus()
	if not diagnostic_focus.is_empty():
		_apply_diagnostic_focus(diagnostic_focus)
		return
	if CreatorContext.take_army_action() == "create_hero":
		_open_add()
		_open_guided_character()
		return
	campaign_select.call_deferred("grab_focus")


func _stable_source_matches(source_key: String, stable_id: String) -> bool:
	return not source_key.is_empty() and not stable_id.is_empty() and str(
		compiler.stable_source_id(source_key)
	) == stable_id


func _diagnostic_unit_type(diagnostic: Dictionary) -> String:
	var owner_id := str(diagnostic.get("owner_id", ""))
	var category := str(diagnostic.get("category", ""))
	for unit_value: Variant in project.get("unitTypes", []):
		if not unit_value is Dictionary:
			continue
		var unit: Dictionary = unit_value
		if category == "unit_types" and _stable_source_matches(str(unit.get("id", "")), owner_id):
			return str(unit.get("id", ""))
		if category == "classes" and _stable_source_matches(str(unit.get("classId", "")), owner_id):
			return str(unit.get("id", ""))
		if category == "factions" and _stable_source_matches(str(unit.get("factionId", "")), owner_id):
			return str(unit.get("id", ""))
	return ""


func _member_location_for_unit(unit_type_id: String) -> Dictionary:
	for index in campaigns.size():
		if not campaigns[index] is Dictionary:
			continue
		var candidate: Dictionary = campaigns[index]
		for member_value: Dictionary in CampaignRoster.members(candidate):
			if str(member_value.get("unitTypeId", "")) == unit_type_id:
				return {"campaign_index": index, "member_id": str(member_value.get("id", ""))}
	return {}


func _apply_diagnostic_focus(diagnostic: Dictionary) -> void:
	var unit_type_id := _diagnostic_unit_type(diagnostic)
	var location := _member_location_for_unit(unit_type_id)
	if not location.is_empty():
		campaign_index = int(location.campaign_index)
		_refresh_campaigns(str(location.member_id))
	var field := _field_label(str(diagnostic.get("field", "role")))
	var subject := str(diagnostic.get(
		"subject", _current_member().get("name", _t("army.fallback.character"))
	)).to_upper()
	_set_status(_t("army.status.fix", {"subject": subject, "field": field}), true)
	match str(diagnostic.get("field", "")).replace("_", "").to_lower():
		"name":
			name_input.call_deferred("grab_focus")
		_:
			role_button.call_deferred("grab_focus")


func _read_source() -> bool:
	var parsed := JSON.new()
	if parsed.parse(source) != OK or not parsed.data is Dictionary:
		_set_status(_t("army.error.source_unreadable"), true)
		return false
	project = parsed.data
	var value: Variant = project.get("campaigns", [])
	campaigns = value if value is Array else []
	return true


func _refresh_campaigns(preferred_member_id := "") -> void:
	refreshing = true
	campaign_select.clear()
	for value: Variant in campaigns:
		if value is Dictionary:
			campaign_select.add_item(str(value.get("name", value.get("id", _t("army.fallback.campaign")))))
	campaign_select.disabled = campaigns.is_empty()
	if campaigns.is_empty():
		members.clear()
		_refresh_members()
		refreshing = false
		return
	if not CreatorContext.campaign_id.is_empty():
		for index in campaigns.size():
			if campaigns[index] is Dictionary and str(campaigns[index].get("id", "")) == CreatorContext.campaign_id:
				campaign_index = index
				break
	campaign_index = clampi(campaign_index, 0, campaigns.size() - 1)
	campaign_select.select(campaign_index)
	CreatorContext.choose_campaign(str(_current_campaign().get("id", "")))
	_refresh_preview_players()
	_collect_members()
	if not preferred_member_id.is_empty():
		for index in members.size():
			if str(members[index].id) == preferred_member_id:
				member_index = index
				break
	_refresh_members()
	refreshing = false


func _collect_members() -> void:
	members = CampaignRoster.members(_current_campaign())
	for member: Dictionary in members:
		member["join_label"] = (
			_t("army.join.starting_company") if str(member.join_node_id).is_empty()
			else _t("army.join.after", {"chapter": str(member.join_node_name).to_upper()})
		)


func _refresh_members() -> void:
	member_select.clear()
	var visible_indices: Array[int] = []
	var query := member_filter.text.strip_edges().to_lower() if member_filter != null else ""
	for index in members.size():
		var member: Dictionary = members[index]
		if not _member_matches_filter(member, query):
			continue
		visible_indices.append(index)
		member_select.add_item(_t("army.member.choice", {
			"name": str(member.get("name", _t("army.fallback.character"))),
			"role": _unit_type_name(str(member.get("unitTypeId", ""))),
		}))
		member_select.set_item_metadata(member_select.item_count - 1, index)
	var available := not visible_indices.is_empty()
	member_select.disabled = not available
	empty_label.visible = not available
	editor_column.visible = available
	if not available:
		member_select.add_item(_t(
			"army.member.no_matches" if not members.is_empty() else "army.member.none"
		))
		empty_label.text = (
			_t("army.member.no_matches_help")
			if not members.is_empty()
			else _t("army.member.empty_help")
		)
		member_index = 0
		_update_actions()
		return
	empty_label.text = _t("army.member.empty_help")
	if not visible_indices.has(member_index):
		member_index = visible_indices[0]
	_select_member_option_for_index(member_index)
	_refresh_member()
	_refresh_all_roles_picker()


func _refresh_all_roles_picker() -> void:
	if all_roles_select == null:
		return
	var previous := _selected_metadata(all_roles_select)
	all_roles_select.clear()
	var roster_role_ids := {}
	for member: Dictionary in members:
		roster_role_ids[str(member.get("unitTypeId", ""))] = true
	for value: Variant in project.get("unitTypes", []):
		if not value is Dictionary:
			continue
		var uid := str(value.get("id", ""))
		var tag := "[Hero]" if roster_role_ids.has(uid) else "[Enemy / Extra]"
		all_roles_select.add_item("%s %s" % [tag, str(value.get("name", uid))])
		all_roles_select.set_item_metadata(all_roles_select.item_count - 1, uid)
	if not previous.is_empty():
		_select_metadata(all_roles_select, previous)
	elif all_roles_select.item_count > 0:
		all_roles_select.select(0)
	if tune_any_role_button != null:
		tune_any_role_button.disabled = all_roles_select.item_count == 0


func _open_selected_any_role() -> void:
	if all_roles_select == null or all_roles_select.selected < 0:
		return
	if not _commit_visible_member(false):
		return
	role_unit_type_id = _selected_metadata(all_roles_select)
	if role_unit_type_id.is_empty():
		return
	_refresh_role_layer()
	role_layer.visible = true
	role_side.grab_focus()


func _member_matches_filter(member: Dictionary, query: String) -> bool:
	if query.is_empty():
		return true
	var searchable := "%s %s %s" % [
		str(member.get("name", "")),
		_unit_type_name(str(member.get("unitTypeId", ""))),
		str(member.get("join_label", "")),
	]
	return searchable.to_lower().contains(query)


func _select_member_option_for_index(index: int) -> void:
	for option in member_select.item_count:
		if int(member_select.get_item_metadata(option)) == index:
			member_select.select(option)
			return


func _filter_members(_value: String) -> void:
	if refreshing:
		return
	if not _commit_visible_member(false):
		return
	_refresh_members()


func _refresh_member() -> void:
	refreshing = true
	var member := _current_member()
	name_input.text = str(member.get("name", ""))
	player_nameable_toggle.set_pressed_no_signal(
		bool(member.get("playerNameable", false))
	)
	var unit_type_id := str(member.get("unitTypeId", ""))
	role_label.text = _t("army.member.role", {"role": _unit_type_name(unit_type_id).to_upper()})
	join_label.text = _t("army.member.joins", {
		"when": str(member.get("join_label", _t("army.join.starting_company"))),
	})
	portrait.texture = null
	if role_icon != null:
		role_icon.texture = null
		role_icon.visible = false
	var preview: Dictionary = compiler.source_character_preview(source, unit_type_id)
	if preview.ok:
		if role_icon != null:
			var icon_tex: Texture2D = art.archetype_icon_texture(int(preview.get("archetype", 0)))
			role_icon.texture = icon_tex
			role_icon.visible = icon_tex != null
		var authored_portrait: Texture2D = art.character_portrait_texture(preview)
		if authored_portrait != null:
			portrait.texture = authored_portrait
		else:
			var frame: Dictionary = art.character_frame(preview, "idle")
			var image := AtlasTexture.new()
			image.atlas = art.character_frame_texture(frame)
			image.region = Rect2(Vector2.ZERO, Vector2(frame.cell_size))
			portrait.texture = image
	preview_label.text = str(member.get("name", _t("army.fallback.character"))).to_upper()
	form_dirty = false
	refreshing = false
	if modifier_layer != null and modifier_layer.visible:
		_refresh_modifier_values()
	_update_actions()


func _current_campaign() -> Dictionary:
	if campaign_index < 0 or campaign_index >= campaigns.size():
		return {}
	return campaigns[campaign_index] if campaigns[campaign_index] is Dictionary else {}


func _current_member() -> Dictionary:
	if member_index < 0 or member_index >= members.size():
		return {}
	return members[member_index]


func _unit_type_name(unit_type_id: String) -> String:
	for value: Variant in project.get("unitTypes", []):
		if value is Dictionary and str(value.get("id", "")) == unit_type_id:
			return str(value.get("name", unit_type_id))
	return unit_type_id


func _unit_type(unit_type_id: String) -> Dictionary:
	for value: Variant in project.get("unitTypes", []):
		if value is Dictionary and str(value.get("id", "")) == unit_type_id:
			return value
	return {}


func _member_class(member: Dictionary) -> Dictionary:
	var unit_type := _unit_type(str(member.get("unitTypeId", "")))
	var class_id := str(unit_type.get("classId", ""))
	for value: Variant in project.get("classes", []):
		if value is Dictionary and str(value.get("id", "")) == class_id:
			return value
	return {}


func _modifier_value(member: Dictionary, key: String) -> int:
	var specificity: Variant = member.get("specificity", {})
	if not specificity is Dictionary:
		return 0
	if key == "rangeBonus":
		return int(specificity.get(key, 0))
	var stats: Variant = specificity.get("stats", {})
	return int(stats.get(key, 0)) if stats is Dictionary else 0


func _base_stat(member: Dictionary, key: String) -> int:
	if key == "rangeBonus":
		return 0
	var unit_class := _member_class(member)
	var stats: Variant = unit_class.get("baseStats", {})
	if not stats is Dictionary:
		return 0
	return int(stats.get(key, 0))


func _open_modifiers() -> void:
	if not _commit_visible_member(false):
		return
	if _current_member().is_empty():
		_set_status(_t("army.error.choose_character"), true)
		return
	modifier_layer.visible = true
	_refresh_modifier_values()
	first_modifier_button.grab_focus()


func _close_modifiers() -> void:
	modifier_layer.visible = false
	customize_button.grab_focus()


func _refresh_modifier_values() -> void:
	var member := _current_member()
	if member.is_empty():
		return
	modifier_role_label.text = _t("army.hero.title", {
		"character": str(member.get("name", _t("army.fallback.character"))).to_upper(),
		"role": _unit_type_name(str(member.get("unitTypeId", ""))).to_upper(),
	})
	for option: Dictionary in HERO_MODIFIERS:
		var key := str(option.key)
		var delta := _modifier_value(member, key)
		var label: Label = modifier_value_labels.get(key)
		if key == "rangeBonus":
			label.text = (
				_t("army.hero.role_default")
				if delta == 0 else _t("army.hero.tiles", {"count": delta})
			)
			continue
		var total := _base_stat(member, key) + delta
		label.text = _t("army.hero.total_default", {"total": total}) if delta == 0 else (
			_t("army.hero.total_delta", {
				"total": total, "delta": ("+" if delta > 0 else "") + str(delta),
			})
		)


func _adjust_modifier(key: String, amount: int) -> void:
	if not _commit_visible_member(false):
		return
	var member := _current_member()
	if member.is_empty():
		return
	var value := _modifier_value(member, key) + amount
	var campaign := _current_campaign()
	var updated: Dictionary = compiler.set_campaign_member_modifier(
		source, str(campaign.get("id", "")), str(member.get("id", "")), key, value
	)
	if not updated.ok:
		_set_status(_t("army.error.not_changed", {"detail": _diagnostic_detail(updated)}), true)
		return
	_push_history(undo_stack, source)
	redo_stack.clear()
	var selected_id := str(member.get("id", ""))
	source = str(updated.source)
	dirty = source != saved_source
	_read_source()
	_collect_members()
	for index in members.size():
		if str(members[index].id) == selected_id:
			member_index = index
			break
	_refresh_member()
	_refresh_modifier_values()
	_set_status(_t("army.status.hero_adjusted", {"stat": _stat_label(key)}), false)


func _open_supplies() -> void:
	if not _commit_visible_member(false):
		return
	if campaigns.is_empty():
		_set_status(_t("army.error.supplies_need_campaign"), true)
		return
	if project.get("items", []).is_empty() and project.get("weapons", []).is_empty():
		_set_status(_t("army.error.supplies_need_content"), true)
		return
	var preferred_timing := _selected_metadata(supply_timing)
	var preferred_kind := _selected_metadata(supply_kind)
	var preferred_asset := _selected_metadata(supply_asset)
	supply_timing.select(-1)
	supply_timing.clear()
	supply_timing.add_item(_t("army.supply.starting"))
	supply_timing.set_item_metadata(0, "")
	var flow: Variant = _current_campaign().get("flow", {})
	if flow is Dictionary:
		for node_value: Variant in flow.get("nodes", []):
			if not node_value is Dictionary:
				continue
			var node: Dictionary = node_value
			if str(node.get("kind", "")) == "terminal":
				continue
			supply_timing.add_item(_t("army.join.after", {
				"chapter": str(node.get("name", _t("army.fallback.chapter"))).to_upper(),
			}))
			supply_timing.set_item_metadata(
				supply_timing.item_count - 1, str(node.get("id", ""))
			)
	supply_kind.select(-1)
	supply_kind.clear()
	if not project.get("items", []).is_empty():
		supply_kind.add_item(_t("army.kind.item"))
		supply_kind.set_item_metadata(supply_kind.item_count - 1, "item")
	if not project.get("weapons", []).is_empty():
		supply_kind.add_item(_t("army.kind.weapon"))
		supply_kind.set_item_metadata(supply_kind.item_count - 1, "weapon")
	_select_metadata(supply_timing, preferred_timing)
	_select_metadata(supply_kind, preferred_kind)
	_refresh_supply_assets()
	_select_metadata(supply_asset, preferred_asset)
	_refresh_supply_value()
	supply_layer.visible = true
	supply_timing.grab_focus()


func _close_supplies() -> void:
	supply_layer.visible = false
	supplies_button.grab_focus()


func _selected_metadata(option: OptionButton) -> String:
	if option == null or option.selected < 0:
		return ""
	return str(option.get_item_metadata(option.selected))


func _select_metadata(option: OptionButton, value: String) -> void:
	if not value.is_empty():
		for index in option.item_count:
			if str(option.get_item_metadata(index)) == value:
				option.select(index)
				return
	if option.item_count > 0:
		option.select(0)


func _refresh_supply_assets(_index: int = 0) -> void:
	if supply_kind.selected < 0:
		return
	var kind := str(supply_kind.get_item_metadata(supply_kind.selected))
	var collection: Array = project.get("items" if kind == "item" else "weapons", [])
	supply_asset.select(-1)
	supply_asset.clear()
	for value: Variant in collection:
		if not value is Dictionary:
			continue
		supply_asset.add_item(str(value.get("name", value.get("id", _t("army.fallback.supply")))))
		supply_asset.set_item_metadata(
			supply_asset.item_count - 1, str(value.get("id", ""))
		)
	if supply_asset.item_count > 0:
		supply_asset.select(0)
	_refresh_supply_value()


func _refresh_supply_value(_index: int = 0) -> void:
	var quantity := _current_supply_quantity()
	supply_value_label.text = _t(
		"army.supply.not_included" if quantity == 0 else "army.supply.quantity",
		{"count": quantity}
	)
	supply_minus_button.disabled = quantity <= 0
	supply_plus_button.disabled = quantity >= 65535


func _current_supply_quantity() -> int:
	if supply_timing.selected < 0 or supply_kind.selected < 0 or supply_asset.selected < 0:
		return 0
	var node_id := str(supply_timing.get_item_metadata(supply_timing.selected))
	var kind := str(supply_kind.get_item_metadata(supply_kind.selected))
	var asset_id := str(supply_asset.get_item_metadata(supply_asset.selected))
	var grants: Array = _current_campaign().get("startingStore", [])
	if not node_id.is_empty():
		grants = []
		var flow: Variant = _current_campaign().get("flow", {})
		if flow is Dictionary:
			for node_value: Variant in flow.get("nodes", []):
				if node_value is Dictionary and str(node_value.get("id", "")) == node_id:
					grants = node_value.get("grants", [])
					break
	var identity_field := "itemId" if kind == "item" else "weaponId"
	for value: Variant in grants:
		if value is Dictionary and str(value.get(identity_field, "")) == asset_id:
			return int(value.get("quantity", 0))
	return 0


func _adjust_supply(amount: int) -> void:
	if supply_timing.selected < 0 or supply_kind.selected < 0 or supply_asset.selected < 0:
		return
	var quantity := clampi(_current_supply_quantity() + amount, 0, 65535)
	var campaign := _current_campaign()
	var kind := str(supply_kind.get_item_metadata(supply_kind.selected))
	var asset_name := supply_asset.get_item_text(supply_asset.selected)
	var updated: Dictionary = compiler.set_campaign_grant(
		source,
		str(campaign.get("id", "")),
		str(supply_timing.get_item_metadata(supply_timing.selected)),
		kind,
		str(supply_asset.get_item_metadata(supply_asset.selected)),
		quantity
	)
	if not updated.ok:
		_set_status(_t("army.error.supply_not_changed", {"detail": _diagnostic_detail(updated)}), true)
		return
	_push_history(undo_stack, source)
	redo_stack.clear()
	source = str(updated.source)
	dirty = source != saved_source
	_read_source()
	_refresh_supply_value()
	_update_actions()
	_set_status(_t(
		"army.status.supply_removed" if quantity == 0 else "army.status.supply_quantity",
		{"name": asset_name.to_upper(), "count": quantity}
	), false)


func _open_loadout() -> void:
	if not _commit_visible_member(false):
		return
	var member := _current_member()
	if member.is_empty():
		_set_status(_t("army.error.choose_character"), true)
		return
	loadout_unit_type_id = str(member.get("unitTypeId", ""))
	var preferred_kind := _selected_metadata(loadout_kind)
	var preferred_asset := _selected_metadata(loadout_asset)
	loadout_kind.select(-1)
	loadout_kind.clear()
	for kind: String in ["weapon", "item", "ability"]:
		if _loadout_choices(kind).is_empty():
			continue
		loadout_kind.add_item(_t("army.kind." + kind + "s"))
		loadout_kind.set_item_metadata(loadout_kind.item_count - 1, kind)
	if loadout_kind.item_count == 0:
		_set_status(_t("army.error.no_compatible_loadout"), true)
		return
	_select_metadata(loadout_kind, preferred_kind)
	_refresh_loadout_assets()
	_select_metadata(loadout_asset, preferred_asset)
	_refresh_loadout_value()
	loadout_layer.visible = true
	loadout_kind.grab_focus()


func _close_loadout() -> void:
	loadout_layer.visible = false
	loadout_button.grab_focus()


func _loadout_choices(kind: String) -> Array:
	var collection_key: String = str({
		"weapon": "weapons",
		"item": "items",
		"ability": "abilities",
	}.get(kind, ""))
	var values: Variant = project.get(collection_key, [])
	if not values is Array:
		return []
	var choices: Array = values
	if kind != "weapon":
		return choices
	var unit_type := _unit_type(loadout_unit_type_id)
	var class_id := str(unit_type.get("classId", ""))
	var unit_class: Dictionary = {}
	for value: Variant in project.get("classes", []):
		if value is Dictionary and str(value.get("id", "")) == class_id:
			unit_class = value
			break
	if not unit_class.has("allowedWeaponTypeIds"):
		return choices
	var allowed_value: Variant = unit_class.get("allowedWeaponTypeIds", [])
	if not allowed_value is Array:
		return []
	var allowed: Array = allowed_value
	var compatible: Array = []
	for value: Variant in choices:
		if value is Dictionary and allowed.has(str(value.get("weaponTypeId", ""))):
			compatible.append(value)
	return compatible


func _refresh_loadout_assets(_index: int = 0) -> void:
	if loadout_kind.selected < 0:
		return
	var preferred_asset := _selected_metadata(loadout_asset)
	var kind := _selected_metadata(loadout_kind)
	loadout_asset.select(-1)
	loadout_asset.clear()
	for value: Variant in _loadout_choices(kind):
		if not value is Dictionary:
			continue
		loadout_asset.add_item(str(value.get("name", value.get("id", _t("army.fallback.choice")))))
		loadout_asset.set_item_metadata(
			loadout_asset.item_count - 1, str(value.get("id", ""))
		)
	_select_metadata(loadout_asset, preferred_asset)
	_refresh_loadout_value()


func _refresh_loadout_value(_index: int = 0) -> void:
	var unit_type := _unit_type(loadout_unit_type_id)
	loadout_role_label.text = _t("army.loadout.every", {
		"role": str(unit_type.get("name", loadout_unit_type_id)).to_upper(),
	})
	loadout_summary_label.text = _t("army.loadout.summary", {
		"weapons": _loadout_names(unit_type, "startingWeaponIds", "weapons"),
		"items": _loadout_names(unit_type, "startingItemIds", "items"),
		"abilities": _loadout_names(unit_type, "abilityIds", "abilities"),
	})
	var included := _current_loadout_included()
	loadout_value_label.text = _t(
		"army.loadout.included" if included else "army.loadout.not_included"
	)
	loadout_value_label.add_theme_color_override(
		"font_color", Color("72e08f") if included else Color("a9bdc9")
	)
	loadout_toggle_button.text = _t(
		"army.loadout.remove" if included else "army.loadout.add"
	)
	loadout_toggle_button.disabled = loadout_asset.selected < 0


func _loadout_names(unit_type: Dictionary, field: String, collection: String) -> String:
	var names: Array[String] = []
	var identities: Variant = unit_type.get(field, [])
	if identities is Array:
		for identity: Variant in identities:
			for value: Variant in project.get(collection, []):
				if value is Dictionary and str(value.get("id", "")) == str(identity):
					names.append(str(value.get("name", identity)))
					break
	return _t("army.none") if names.is_empty() else ", ".join(names)


func _current_loadout_included() -> bool:
	if loadout_kind.selected < 0 or loadout_asset.selected < 0:
		return false
	var field: String = str({
		"weapon": "startingWeaponIds",
		"item": "startingItemIds",
		"ability": "abilityIds",
	}.get(_selected_metadata(loadout_kind), ""))
	var values: Variant = _unit_type(loadout_unit_type_id).get(field, [])
	return values is Array and values.has(_selected_metadata(loadout_asset))


func _toggle_loadout() -> void:
	if loadout_kind.selected < 0 or loadout_asset.selected < 0:
		return
	var kind := _selected_metadata(loadout_kind)
	var asset_id := _selected_metadata(loadout_asset)
	var asset_name := loadout_asset.get_item_text(loadout_asset.selected)
	var included := not _current_loadout_included()
	var selected_member_id := str(_current_member().get("id", ""))
	var updated: Dictionary = compiler.set_unit_type_kit_entry(
		source, loadout_unit_type_id, kind, asset_id, included
	)
	if not updated.ok:
		_set_status(_t("army.error.role_not_changed", {"detail": _diagnostic_detail(updated)}), true)
		return
	_push_history(undo_stack, source)
	redo_stack.clear()
	source = str(updated.source)
	dirty = source != saved_source
	_read_source()
	_collect_members()
	for index in members.size():
		if str(members[index].id) == selected_member_id:
			member_index = index
			break
	_refresh_member()
	_select_metadata(loadout_kind, kind)
	_refresh_loadout_assets()
	_select_metadata(loadout_asset, asset_id)
	_refresh_loadout_value()
	_set_status(_t(
		"army.status.loadout_added" if included else "army.status.loadout_removed",
		{"name": asset_name.to_upper()}
	), false)


func _open_role() -> void:
	if not _commit_visible_member(false):
		return
	var member := _current_member()
	if member.is_empty():
		_set_status(_t("army.error.choose_character"), true)
		return
	role_unit_type_id = str(member.get("unitTypeId", ""))
	_refresh_role_layer()
	role_layer.visible = true
	role_side.grab_focus()


func _close_role() -> void:
	role_layer.visible = false
	role_button.grab_focus()


func _role_unit_type() -> Dictionary:
	return _unit_type(role_unit_type_id)


func _role_class() -> Dictionary:
	var class_id := str(_role_unit_type().get("classId", ""))
	for value: Variant in project.get("classes", []):
		if value is Dictionary and str(value.get("id", "")) == class_id:
			return value
	return {}


func _role_class_users(class_id: String) -> int:
	var count := 0
	for value: Variant in project.get("unitTypes", []):
		if value is Dictionary and str(value.get("classId", "")) == class_id:
			count += 1
	return count


func _refresh_role_layer() -> void:
	role_refreshing = true
	var unit_type := _role_unit_type()
	var unit_class := _role_class()
	role_title_label.text = str(unit_type.get("name", _t("army.fallback.role"))).to_upper()
	var class_id := str(unit_class.get("id", ""))
	var users := _role_class_users(class_id)
	var shared := users > 1
	role_scope_label.text = _t(
		"army.role.shared" if shared else "army.role.independent", {"count": users}
	)
	role_scope_label.add_theme_color_override(
		"font_color", Color("ffca6a") if shared else Color("72e08f")
	)
	role_detach_button.visible = shared
	role_side.clear()
	role_side.add_item(_t("army.role.no_default_side"))
	role_side.set_item_metadata(0, "")
	for value: Variant in project.get("factions", []):
		if value is Dictionary:
			role_side.add_item(str(value.get("name", value.get("id", _t("army.fallback.side")))))
			role_side.set_item_metadata(
				role_side.item_count - 1, str(value.get("id", ""))
			)
	_select_metadata(role_side, str(unit_type.get("factionId", "")))
	var movement := "walk"
	var traversal: Variant = unit_class.get("traversal", {})
	if traversal is Dictionary:
		if bool(traversal.get("flying", false)):
			movement = "fly"
		else:
			var crossings: Variant = traversal.get("crossings", [])
			if crossings is Array:
				if crossings.has("water") and crossings.has("heights"):
					movement = "water_heights"
				elif crossings.has("water"):
					movement = "water"
				elif crossings.has("heights"):
					movement = "heights"
	_select_metadata(role_movement, movement)
	role_movement.disabled = shared
	var preferred_family := _selected_metadata(role_family)
	role_family.clear()
	for value: Variant in project.get("weaponTypes", []):
		if value is Dictionary:
			role_family.add_item(str(value.get("name", value.get("id", _t("army.fallback.family")))))
			role_family.set_item_metadata(
				role_family.item_count - 1, str(value.get("id", ""))
			)
	_select_metadata(role_family, preferred_family)
	role_family.disabled = role_family.item_count == 0
	role_family_toggle_button.disabled = shared or role_family.item_count == 0
	role_family_toggle_button.text = _t(
		"army.role.disallow_family" if _role_family_allowed() else "army.role.allow_family"
	)
	role_behavior_button.disabled = shared
	role_behavior_button.text = _t(
		"army.role.can_act_after_attack"
		if bool(unit_class.get("actsAfterAttacking", false))
		else "army.role.attack_ends_activation"
	)
	var stats: Variant = unit_class.get("baseStats", {})
	for definition: Dictionary in ROLE_STATS:
		var key := str(definition.key)
		var fallback := 1 if key in ["health", "actionPoints", "speed"] else 0
		role_stat_labels[key].text = str(int(stats.get(key, fallback)))
	for button: Button in role_stat_buttons:
		button.disabled = shared
	role_refreshing = false


func _role_family_allowed() -> bool:
	if role_family == null or role_family.selected < 0:
		return false
	var unit_class := _role_class()
	if not unit_class.has("allowedWeaponTypeIds"):
		return true
	var allowed: Variant = unit_class.get("allowedWeaponTypeIds", [])
	return allowed is Array and allowed.has(_selected_metadata(role_family))


func _refresh_role_family(_index: int = 0) -> void:
	if role_refreshing:
		return
	role_family_toggle_button.text = _t(
		"army.role.disallow_family" if _role_family_allowed() else "army.role.allow_family"
	)


func _toggle_role_family() -> void:
	if role_family.selected < 0 or role_family_toggle_button.disabled:
		return
	var candidate := _role_project_with_class()
	if candidate.is_empty():
		return
	var unit_class: Dictionary = candidate.unit_class
	var allowed: Array = []
	if unit_class.has("allowedWeaponTypeIds"):
		var existing: Variant = unit_class.get("allowedWeaponTypeIds", [])
		if existing is Array:
			allowed = existing.duplicate()
	else:
		for value: Variant in project.get("weaponTypes", []):
			if value is Dictionary:
				allowed.append(str(value.get("id", "")))
	var family_id := _selected_metadata(role_family)
	if allowed.has(family_id):
		allowed.erase(family_id)
	else:
		allowed.append(family_id)
	unit_class.allowedWeaponTypeIds = allowed
	candidate.classes[candidate.class_index] = unit_class
	_accept_role_project(candidate.project, _t("army.status.role_families"))


func _open_role_dependency_review() -> void:
	_open_dependency_review(
		"class", str(_role_class().get("id", "")), role_dependency_button
	)


func _open_faction_dependency_review() -> void:
	_open_dependency_review(
		"faction", str(_role_unit_type().get("factionId", "")), faction_dependency_button
	)


func _open_dependency_review(
	category: String, preferred_id: String, return_button: Button
) -> void:
	if not _commit_visible_member(false):
		return
	dependency_category = category
	dependency_id = preferred_id
	dependency_return_button = return_button
	_refresh_dependency_choices(preferred_id)
	_refresh_dependency_review()
	dependency_layer.visible = true
	if dependency_delete_button.disabled:
		dependency_close_button.grab_focus()
	else:
		dependency_delete_button.grab_focus()


func _close_dependency_review() -> void:
	dependency_layer.visible = false
	if (
		dependency_return_button != null
		and is_instance_valid(dependency_return_button)
		and dependency_return_button.is_inside_tree()
	):
		dependency_return_button.grab_focus()


func _dependency_collection_key(category: String) -> String:
	return str({"class": "classes", "faction": "factions"}.get(category, ""))


func _refresh_dependency_choices(preferred_id := "") -> void:
	dependency_kind_select.clear()
	var collection_key := _dependency_collection_key(dependency_category)
	var collection: Array = project.get(collection_key, [])
	for value: Variant in collection:
		if not value is Dictionary:
			continue
		dependency_kind_select.add_item(str(value.get(
			"name", value.get("id", _t("army.fallback.unnamed"))
		)))
		dependency_kind_select.set_item_metadata(
			dependency_kind_select.item_count - 1, str(value.get("id", ""))
		)
	_select_metadata(dependency_kind_select, preferred_id)
	dependency_kind_select.disabled = dependency_kind_select.item_count <= 1
	dependency_id = _selected_metadata(dependency_kind_select)


func _select_dependency_choice(index: int) -> void:
	if index < 0 or index >= dependency_kind_select.item_count:
		dependency_id = ""
	else:
		dependency_id = str(dependency_kind_select.get_item_metadata(index))
	_refresh_dependency_review()


func _dependency_decision(category: String, identity: String) -> Dictionary:
	return ProjectContentDependencyIndex.new(project).deletion_decision(category, identity)


func _dependency_kind_name() -> String:
	return _t(
		"army.kind.role_name" if dependency_category == "class" else "army.kind.side_name"
	)


func _dependency_kind_label() -> String:
	return _t("army.kind.role" if dependency_category == "class" else "army.kind.side")


func _dependency_summary(decision: Dictionary) -> String:
	var reason := str(decision.get("reason", "unsupported_request"))
	var kind := _dependency_kind_name()
	var name := str(decision.get("name", dependency_id))
	var count: int = decision.get("uses", []).size()
	match reason:
		"library_content":
			return _t("army.delete.summary.library", {"kind": kind})
		"content_not_found":
			return _t("army.delete.summary.missing", {"kind": kind})
		"unused":
			return _t("army.delete.summary.unused", {"kind": kind, "name": name})
		"in_use":
			return _t(
				"army.delete.summary.in_use_one"
				if count == 1 else "army.delete.summary.in_use_many",
				{"kind": kind, "name": name, "count": count}
			)
	return _t("army.delete.summary.unavailable")


func _dependency_section_label(section: String) -> String:
	var message_id := str({
		"Project": "army.delete.section.project",
		"Presentation": "army.delete.section.presentation",
		"Roster": "army.delete.section.roster",
		"Rosters": "army.delete.section.rosters",
		"Campaigns": "army.delete.section.campaigns",
		"Battles": "army.delete.section.battles",
	}.get(section, ""))
	return _t(message_id) if not message_id.is_empty() else section.to_upper()


func _dependency_owner_name(use: Dictionary) -> String:
	var owner_kind := str(use.get("owner_category", ""))
	var owner_id := str(use.get("owner_id", ""))
	if owner_id.is_empty():
		return _t("army.delete.project_owner")
	var collection_key := str({
		"unit_type": "unitTypes", "campaign": "campaigns", "class": "classes",
		"faction": "factions",
	}.get(owner_kind, ""))
	if not collection_key.is_empty():
		var found := _record_name(project.get(collection_key, []), owner_id)
		if not found.is_empty():
			return found
	if owner_kind in ["battle", "campaign_node"]:
		for campaign_value: Variant in project.get("campaigns", []):
			if not campaign_value is Dictionary:
				continue
			var flow: Variant = campaign_value.get("flow", {})
			if flow is Dictionary:
				var found := _record_name(flow.get("nodes", []), owner_id)
				if not found.is_empty():
					return _t("army.delete.owner_in_campaign", {
						"campaign": str(campaign_value.get(
							"name", campaign_value.get("id", _t("army.fallback.campaign"))
						)),
						"node": found,
					})
	return owner_id.replace("_", " ").capitalize()


func _record_name(values: Variant, identity: String) -> String:
	if values is Array:
		for value: Variant in values:
			if value is Dictionary and str(value.get("id", "")) == identity:
				return str(value.get("name", identity.replace("_", " ").capitalize()))
	return ""


func _delete_reason(reason: String) -> String:
	return _t(str({
		"unsupported_request": "army.delete.reason.unavailable",
		"library_content": "army.delete.reason.shared",
		"content_not_found": "army.delete.reason.missing",
		"in_use": "army.delete.reason.in_use",
	}.get(reason, "army.delete.reason.unsafe")))


func _refresh_dependency_review() -> Dictionary:
	var decision := _dependency_decision(dependency_category, dependency_id)
	var category_label := _dependency_kind_label()
	dependency_heading.text = _t("army.delete.where_used", {
		"kind": category_label, "name": str(decision.get("name", dependency_id)).to_upper(),
	})
	dependency_summary.text = _dependency_summary(decision)
	var lines: Array[String] = []
	for value: Variant in decision.get("uses", []):
		if value is Dictionary:
			var label := str(value.get("label", "")).strip_edges()
			if not label.is_empty():
				lines.append("• %s: %s" % [_dependency_section_label(str(value.get("section", "Project"))), label])
			else:
				lines.append(_t("army.delete.use", {
					"section": _dependency_section_label(str(value.get("section", "Project"))),
					"owner": _dependency_owner_name(value),
				}))
	dependency_uses.text = (
		"\n\n".join(lines)
		if not lines.is_empty()
		else _t("army.delete.no_uses", {"kind": _dependency_kind_name()})
	)
	var allowed := (
		dependency_category in ["class", "faction"]
		and bool(decision.get("allowed", false))
	)
	dependency_delete_button.disabled = not allowed
	dependency_delete_button.text = _t(
		"army.delete.confirm" if allowed else "army.delete.cannot", {"kind": category_label}
	)
	return decision


func _confirm_dependency_delete() -> bool:
	var decision := _refresh_dependency_review()
	if (
		dependency_category not in ["class", "faction"]
		or not bool(decision.get("allowed", false))
	):
		_set_status(_t("army.error.not_deleted", {
			"reason": _delete_reason(str(decision.get("reason", "unsupported_request"))),
		}), true)
		return false
	var collection_key := _dependency_collection_key(dependency_category)
	var candidate := project.duplicate(true)
	var collection: Array = candidate.get(collection_key, []).duplicate(true)
	var remove_index := -1
	for index in collection.size():
		if (
			collection[index] is Dictionary
			and str(collection[index].get("id", "")) == dependency_id
		):
			remove_index = index
			break
	if remove_index < 0:
		_set_status(_t("army.error.delete_missing"), true)
		_refresh_dependency_review()
		return false
	var removed_name := str(collection[remove_index].get("name", dependency_id))
	collection.remove_at(remove_index)
	candidate[collection_key] = collection
	if not _accept_role_project(
		candidate,
		_t("army.status.deleted", {
			"kind": _dependency_kind_label(), "name": removed_name.to_upper(),
		})
	):
		return false
	dependency_layer.visible = false
	if (
		dependency_return_button != null
		and is_instance_valid(dependency_return_button)
		and dependency_return_button.is_inside_tree()
	):
		dependency_return_button.grab_focus()
	return true


func _open_new_side() -> void:
	side_name.text = ""
	side_colour.select(0)
	side_layer.visible = true
	side_name.grab_focus()


func _close_new_side() -> void:
	side_layer.visible = false
	role_side_new_button.grab_focus()


func _next_side_id() -> String:
	var used: Array[String] = []
	for value: Variant in project.get("factions", []):
		if value is Dictionary:
			used.append(str(value.get("id", "")))
	var sequence := 1
	while used.has("side_%d" % sequence):
		sequence += 1
	return "side_%d" % sequence


func _create_side() -> void:
	var name := side_name.text.strip_edges()
	if name.is_empty():
		_set_status(_t("army.error.side_name"), true)
		return
	var side_id := _next_side_id()
	var candidate: Dictionary = project.duplicate(true)
	var factions: Array = candidate.get("factions", []).duplicate(true)
	var faction := {"id": side_id, "name": name}
	var colour := _selected_metadata(side_colour)
	if not colour.is_empty():
		faction.color = colour
	factions.append(faction)
	candidate.factions = factions
	var unit_types: Array = candidate.get("unitTypes", []).duplicate(true)
	for index in unit_types.size():
		if unit_types[index] is Dictionary and str(unit_types[index].get("id", "")) == role_unit_type_id:
			unit_types[index].factionId = side_id
			break
	candidate.unitTypes = unit_types
	if not _accept_role_project(candidate, _t("army.status.side_created", {"name": name.to_upper()})):
		return
	side_layer.visible = false
	role_side.grab_focus()


func _open_role_inventory() -> void:
	inventory_editor.open(source, project, str(_current_campaign().get("id", "")), role_unit_type_id, role_inventory_button)


func _accept_inventory_edit(updated: Dictionary) -> void:
	if not updated.ok: return
	_accept_role_project(JSON.parse_string(str(updated.source)), _t("inventory.saved_draft"))


func _open_growth() -> void:
	_refresh_growth_layer()
	growth_layer.visible = true
	growth_style.grab_focus()


func _close_growth() -> void:
	for input: SpinBox in growth_values.values():
		if input.get_line_edit().has_focus():
			input.apply()
			break
	if not CreatorContext.force_growth_target.is_empty():
		if dirty and not _save():
			return
		CreatorContext.request_map_action("return_from_force_growth")
		get_tree().change_scene_to_file("res://map_editor.tscn")
		return
	growth_layer.visible = false
	role_growth_button.grab_focus()


func _refresh_growth_layer() -> void:
	role_refreshing = true
	var unit_type := _role_unit_type()
	growth_title_label.text = _t("army.growth.role_title", {
		"role": str(unit_type.get("name", _t("army.fallback.role"))).to_upper(),
	})
	_select_metadata(growth_style, str(unit_type.get("characterStyleId", "")))
	_select_metadata(growth_figure, str(unit_type.get("characterFigureId", "")))
	if growth_archetype != null:
		_select_metadata(growth_archetype, str(unit_type.get("characterArchetypeId", "")))
	if growth_preview != null:
		growth_preview.texture = _unit_portrait_texture(unit_type)
	growth_drop.clear()
	growth_drop.add_item(_t("army.growth.no_drop"))
	growth_drop.set_item_metadata(0, "")
	for value: Variant in project.get("items", []):
		if value is Dictionary:
			growth_drop.add_item(str(value.get("name", value.get("id", _t("army.fallback.item")))))
			growth_drop.set_item_metadata(
				growth_drop.item_count - 1, str(value.get("id", ""))
			)
	var drop_id := str(unit_type.get("dropItemId", ""))
	_select_metadata(growth_drop, drop_id)
	growth_values.experienceAward.set_value_no_signal(float(unit_type.get("experienceAward", 0)))
	growth_values.experiencePerLevel.set_value_no_signal(float(unit_type.get("experiencePerLevel", 100)))
	growth_values.healingExperience.set_value_no_signal(float(unit_type.get("healingExperience", 0)))
	growth_values.dropChance.set_value_no_signal(float(unit_type.get("dropChance", 100)))
	var rates: Variant = unit_type.get("growthRates", {})
	for definition: Dictionary in GROWTH_STATS:
		var key := str(definition.key)
		growth_values[key].set_value_no_signal(float(rates.get(key, 0)))
	var has_drop := not _selected_metadata(growth_drop).is_empty()
	growth_values.dropChance.editable = has_drop
	for button: Button in growth_drop_buttons:
		button.disabled = not has_drop
	role_refreshing = false


func _role_project_with_unit() -> Dictionary:
	var candidate: Dictionary = project.duplicate(true)
	var unit_types: Array = candidate.get("unitTypes", [])
	for index in unit_types.size():
		if unit_types[index] is Dictionary and str(unit_types[index].get("id", "")) == role_unit_type_id:
			return {
				"project": candidate,
				"unit_types": unit_types,
				"unit_index": index,
				"unit_type": unit_types[index].duplicate(true),
			}
	return {}


func _change_growth_choice(_index: int, field: String) -> void:
	if role_refreshing:
		return
	var candidate := _role_project_with_unit()
	if candidate.is_empty():
		return
	var unit_type: Dictionary = candidate.unit_type
	var option: OptionButton = growth_style if field == "characterStyleId" else growth_figure
	var value := _selected_metadata(option)
	if value.is_empty():
		unit_type.erase(field)
	else:
		unit_type[field] = value
	candidate.unit_types[candidate.unit_index] = unit_type
	if _accept_role_project(candidate.project, _t("army.status.role_appearance")):
		_refresh_growth_layer()


func _change_growth_drop(_index: int) -> void:
	if role_refreshing:
		return
	var candidate := _role_project_with_unit()
	if candidate.is_empty():
		return
	var unit_type: Dictionary = candidate.unit_type
	var drop_id := _selected_metadata(growth_drop)
	if drop_id.is_empty():
		unit_type.erase("dropItemId")
		unit_type.erase("dropChance")
	else:
		unit_type.dropItemId = drop_id
		if not unit_type.has("dropChance"):
			unit_type.dropChance = 100
	candidate.unit_types[candidate.unit_index] = unit_type
	if _accept_role_project(candidate.project, _t("army.status.role_drop")):
		_refresh_growth_layer()


func _set_role_detail(value: float, key: String) -> void:
	var candidate := _role_project_with_unit()
	if candidate.is_empty():
		return
	var unit_type: Dictionary = candidate.unit_type
	if key in ["experienceAward", "experiencePerLevel", "healingExperience", "dropChance"]:
		if value == 0 or (key == "experiencePerLevel" and value == 100):
			unit_type.erase(key)
		else:
			unit_type[key] = int(value)
	else:
		var rates: Dictionary = unit_type.get("growthRates", {}).duplicate(true)
		if value == 0:
			rates.erase(key)
		else:
			rates[key] = int(value)
		if rates.is_empty():
			unit_type.erase("growthRates")
		else:
			unit_type.growthRates = rates
	candidate.unit_types[candidate.unit_index] = unit_type
	_accept_role_project(candidate.project, _t("army.status.role_progression"))
	_refresh_growth_layer()


func _change_role_side(_index: int) -> void:
	if role_refreshing:
		return
	var candidate: Dictionary = project.duplicate(true)
	var unit_types: Array = candidate.get("unitTypes", [])
	for index in unit_types.size():
		if unit_types[index] is Dictionary and str(unit_types[index].get("id", "")) == role_unit_type_id:
			var unit_type: Dictionary = unit_types[index]
			var faction_id := _selected_metadata(role_side)
			if faction_id.is_empty():
				unit_type.erase("factionId")
			else:
				unit_type.factionId = faction_id
			unit_types[index] = unit_type
			break
	candidate.unitTypes = unit_types
	_accept_role_project(candidate, _t("army.status.role_side"))


func _change_role_movement(_index: int) -> void:
	if role_refreshing or role_movement.disabled:
		return
	var candidate := _role_project_with_class()
	if candidate.is_empty():
		return
	var unit_class: Dictionary = candidate.unit_class
	match _selected_metadata(role_movement):
		"fly":
			unit_class.traversal = {"flying": true}
		"water":
			unit_class.traversal = {"crossings": ["water"]}
		"heights":
			unit_class.traversal = {"crossings": ["heights"]}
		"water_heights":
			unit_class.traversal = {"crossings": ["water", "heights"]}
		_:
			unit_class.erase("traversal")
	candidate.classes[candidate.class_index] = unit_class
	_accept_role_project(candidate.project, _t("army.status.role_movement"))


func _toggle_role_behavior() -> void:
	var candidate := _role_project_with_class()
	if candidate.is_empty() or role_behavior_button.disabled:
		return
	var unit_class: Dictionary = candidate.unit_class
	if bool(unit_class.get("actsAfterAttacking", false)):
		unit_class.erase("actsAfterAttacking")
	else:
		unit_class.actsAfterAttacking = true
	candidate.classes[candidate.class_index] = unit_class
	_accept_role_project(candidate.project, _t("army.status.role_turn_rule"))


func _adjust_role_stat(key: String, amount: int) -> void:
	var candidate := _role_project_with_class()
	if candidate.is_empty():
		return
	var unit_class: Dictionary = candidate.unit_class
	var stats: Dictionary = unit_class.get("baseStats", {}).duplicate(true)
	for definition: Dictionary in ROLE_STATS:
		if str(definition.key) != key:
			continue
		var fallback := 1 if key in ["health", "actionPoints", "speed"] else 0
		stats[key] = clampi(
			int(stats.get(key, fallback)) + amount,
			int(definition.minimum),
			int(definition.maximum)
		)
		break
	unit_class.baseStats = stats
	candidate.classes[candidate.class_index] = unit_class
	_accept_role_project(candidate.project, _t("army.status.role_baseline"))


func _role_project_with_class() -> Dictionary:
	var candidate: Dictionary = project.duplicate(true)
	var classes: Array = candidate.get("classes", [])
	var class_id := str(_role_unit_type().get("classId", ""))
	for index in classes.size():
		if classes[index] is Dictionary and str(classes[index].get("id", "")) == class_id:
			return {
				"project": candidate,
				"classes": classes,
				"class_index": index,
				"unit_class": classes[index].duplicate(true),
			}
	return {}


func _detach_role_baseline() -> void:
	var candidate: Dictionary = project.duplicate(true)
	var unit_types: Array = candidate.get("unitTypes", [])
	var classes: Array = candidate.get("classes", [])
	var unit_index := -1
	var class_index := -1
	var old_class_id := ""
	for index in unit_types.size():
		if unit_types[index] is Dictionary and str(unit_types[index].get("id", "")) == role_unit_type_id:
			unit_index = index
			old_class_id = str(unit_types[index].get("classId", ""))
			break
	for index in classes.size():
		if classes[index] is Dictionary and str(classes[index].get("id", "")) == old_class_id:
			class_index = index
			break
	if unit_index < 0 or class_index < 0:
		_set_status(_t("army.error.baseline_missing"), true)
		return
	var new_class_id := _next_class_id(role_unit_type_id)
	var copied: Dictionary = classes[class_index].duplicate(true)
	copied.id = new_class_id
	copied.name = str(unit_types[unit_index].get("name", _t("army.fallback.role")))
	classes.append(copied)
	unit_types[unit_index].classId = new_class_id
	candidate.classes = classes
	candidate.unitTypes = unit_types
	_accept_role_project(candidate, _t("army.status.baseline_independent"))


func _accept_role_project(candidate: Dictionary, message: String) -> bool:
	var selected_member_id := str(_current_member().get("id", ""))
	var portable: Dictionary = _integer_numbers(candidate)
	var candidate_source := JSON.stringify(portable, "  ", true) + "\n"
	if candidate_source == source:
		return true
	var checked: Dictionary = compiler.compile_source_json(candidate_source)
	if not checked.ok:
		_set_status(_t("army.error.role_not_changed", {"detail": _diagnostic_detail(checked)}), true)
		_refresh_role_layer()
		return false
	_push_history(undo_stack, source)
	redo_stack.clear()
	source = candidate_source
	project = portable
	dirty = source != saved_source
	var campaign_value: Variant = project.get("campaigns", [])
	campaigns = campaign_value if campaign_value is Array else []
	_collect_members()
	for index in members.size():
		if str(members[index].get("id", "")) == selected_member_id:
			member_index = index
			break
	_refresh_member()
	_refresh_role_layer()
	_update_actions()
	_set_status(message, false)
	return true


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


func _select_campaign(index: int) -> void:
	if refreshing or index < 0 or index >= campaigns.size():
		return
	if not _commit_visible_member(false):
		campaign_select.select(campaign_index)
		return
	campaign_index = index
	CreatorContext.choose_campaign(str(_current_campaign().get("id", "")))
	_refresh_preview_players()
	member_index = 0
	_collect_members()
	_refresh_members()
	member_select.grab_focus()


func _select_member(index: int) -> void:
	if refreshing or index < 0 or index >= member_select.item_count:
		return
	if not _commit_visible_member(false):
		_select_member_option_for_index(member_index)
		return
	member_index = int(member_select.get_item_metadata(index))
	if member_index < 0 or member_index >= members.size():
		return
	_refresh_member()
	name_input.grab_focus()


func _mark_form_dirty(_value: Variant = null) -> void:
	if refreshing:
		return
	form_dirty = true
	_update_actions()


func _set_player_nameable(enabled: bool) -> void:
	if refreshing:
		return
	if not _commit_visible_member(false):
		player_nameable_toggle.set_pressed_no_signal(
			bool(_current_member().get("playerNameable", false))
		)
		return
	var member := _current_member()
	if member.is_empty():
		_set_status(_t("army.error.choose_character"), true)
		return
	var campaign := _current_campaign()
	var updated: Dictionary = compiler.set_campaign_member_player_nameable(
		source, str(campaign.get("id", "")), str(member.get("id", "")), enabled
	)
	if not updated.ok:
		player_nameable_toggle.set_pressed_no_signal(
			bool(member.get("playerNameable", false))
		)
		_set_status(_t("army.error.name_choice", {"detail": _diagnostic_detail(updated)}), true)
		return
	_push_history(undo_stack, source)
	redo_stack.clear()
	var selected_id := str(member.get("id", ""))
	source = str(updated.source)
	dirty = source != saved_source
	_read_source()
	_collect_members()
	for index in members.size():
		if str(members[index].id) == selected_id:
			member_index = index
			break
	_refresh_members()
	_set_status(_t(
		"army.status.player_nameable" if enabled else "army.status.authored_name_fixed"
	), false)


func _commit_visible_member(announce: bool) -> bool:
	if not form_dirty:
		return true
	var member := _current_member()
	if member.is_empty():
		_set_status(_t("army.error.choose_character"), true)
		return false
	var name := name_input.text.strip_edges()
	if name.is_empty():
		_set_status(_t("army.error.character_name"), true)
		return false
	if name == str(member.get("name", "")):
		form_dirty = false
		_update_actions()
		return true
	var campaign := _current_campaign()
	var updated: Dictionary = compiler.rename_campaign_member(
		source, str(campaign.get("id", "")), str(member.get("id", "")), name
	)
	if not updated.ok:
		_set_status(_t("army.error.name_not_changed", {"detail": _diagnostic_detail(updated)}), true)
		return false
	_push_history(undo_stack, source)
	redo_stack.clear()
	var selected_id := str(member.get("id", ""))
	source = str(updated.source)
	dirty = source != saved_source
	_read_source()
	_collect_members()
	for index in members.size():
		if str(members[index].id) == selected_id:
			member_index = index
			break
	form_dirty = false
	_refresh_members()
	if announce:
		_set_status(_t("army.status.renamed", {"name": name.to_upper()}), false)
	_update_actions()
	return true


func _open_add() -> void:
	if not _commit_visible_member(false):
		return
	if campaigns.is_empty() or project.get("unitTypes", []).is_empty():
		_set_status(_t("army.error.add_needs_campaign_role"), true)
		return
	add_name.text = "New Hero"
	_populate_add_roles()
	add_join.clear()
	add_join.add_item(_t("army.join.starting_company"))
	add_join.set_item_metadata(0, "")
	var flow: Variant = _current_campaign().get("flow", {})
	if flow is Dictionary:
		for node_value: Variant in flow.get("nodes", []):
			if not node_value is Dictionary:
				continue
			var node: Dictionary = node_value
			if str(node.get("kind", "")) == "terminal":
				continue
			add_join.add_item(_t("army.join.after", {
				"chapter": str(node.get("name", _t("army.fallback.chapter"))).to_upper(),
			}))
			add_join.set_item_metadata(
				add_join.item_count - 1, str(node.get("id", ""))
			)
	add_join.select(0)
	add_layer.visible = true
	add_name.grab_focus()
	add_name.select_all()


func _populate_add_roles(preferred_role_id := "") -> void:
	add_role.clear()
	for value: Variant in project.get("unitTypes", []):
		if value is Dictionary:
			add_role.add_item(str(value.get("name", value.get("id", _t("army.fallback.role")))))
			add_role.set_item_metadata(
				add_role.item_count - 1, str(value.get("id", ""))
			)
	_select_metadata(add_role, preferred_role_id)


func _close_add() -> void:
	add_layer.visible = false
	add_button.grab_focus()


func _open_guided_character() -> void:
	guide_name.text = "New Hero"
	guide_role_name.text = "New Role"
	_populate_named_choices(guide_template, project.get("unitTypes", []), _selected_metadata(add_role))
	_populate_named_choices(guide_side, project.get("factions", []), "")
	_populate_named_choices(guide_weapon, project.get("weapons", []), "")
	guide_style.clear()
	for style: String in ["medieval", "sengoku", "mythical", "nature", "pirates", "undead", "scifi"]:
		guide_style.add_item(_t("army.style." + style))
		guide_style.set_item_metadata(guide_style.item_count - 1, style)
	guide_figure.clear()
	for figure: Dictionary in [
		{"id": "first", "label": _t("army.figure.first_body")},
		{"id": "second", "label": _t("army.figure.second_body")},
	]:
		guide_figure.add_item(str(figure.label))
		guide_figure.set_item_metadata(guide_figure.item_count - 1, str(figure.id))
	_copy_option_items(add_join, guide_join)
	_apply_guide_template_defaults()
	_select_metadata(guide_defeat, "inherit")
	guide_layer.visible = true
	guide_name.grab_focus()
	guide_name.select_all()


func _close_guided_character() -> void:
	guide_layer.visible = false
	add_name.grab_focus()


func _populate_named_choices(option: OptionButton, values: Variant, preferred: String) -> void:
	option.clear()
	if values is Array:
		for value: Variant in values:
			if value is Dictionary:
				option.add_item(str(value.get("name", value.get("id", _t("army.fallback.choice")))))
				option.set_item_metadata(option.item_count - 1, str(value.get("id", "")))
	_select_metadata(option, preferred)


func _copy_option_items(source_option: OptionButton, target: OptionButton) -> void:
	target.clear()
	for index in source_option.item_count:
		target.add_item(source_option.get_item_text(index))
		target.set_item_metadata(index, source_option.get_item_metadata(index))
	if target.item_count > 0:
		target.select(source_option.selected if source_option.selected >= 0 else 0)


func _apply_guide_template_defaults(_index: int = 0) -> void:
	var unit_type := _unit_type(_selected_metadata(guide_template))
	if unit_type.is_empty():
		return
	guide_role_name.text = "%s Role" % str(unit_type.get("name", "New"))
	_select_metadata(
		guide_style,
		str(unit_type.get("characterStyleId", project.get("characterStyleId", "medieval")))
	)
	_select_metadata(
		guide_figure,
		str(unit_type.get("characterFigureId", project.get("characterFigureId", "first")))
	)
	_select_metadata(guide_side, str(unit_type.get("factionId", "")))
	var weapons: Variant = unit_type.get("startingWeaponIds", [])
	if weapons is Array and not weapons.is_empty():
		_select_metadata(guide_weapon, str(weapons[0]))
	guide_affinity_ids = _role_weapon_affinities(unit_type)
	_ensure_guide_weapon_affinity()


func _randomize_guided_character() -> void:
	var names := ["Alden", "Bria", "Corin", "Dara", "Elian", "Fara", "Galen", "Hana"]
	guide_name.text = str(names[guide_rng.randi_range(0, names.size() - 1)])
	guide_role_name.text = "%s Role" % guide_name.text
	_random_option(guide_template)
	_random_option(guide_style)
	_random_option(guide_figure)
	_random_option(guide_side)
	_random_option(guide_weapon)
	guide_affinity_ids = []
	_ensure_guide_weapon_affinity()
	_set_status(_t("army.status.random_ready"), false)


func _random_option(option: OptionButton) -> void:
	if option.item_count > 0:
		option.select(guide_rng.randi_range(0, option.item_count - 1))


func _create_guided_character() -> void:
	_refresh_guide_feedback()
	if guide_create_button.disabled:
		_reveal_form_feedback(guide_feedback_label)
		return
	var character_name := guide_name.text.strip_edges()
	var role_name := guide_role_name.text.strip_edges()
	if (
		character_name.is_empty() or role_name.is_empty()
		or guide_template.selected < 0 or guide_join.selected < 0
	):
		_set_status(_t("army.error.guided_required"), true)
		return
	var role_id := _next_role_id()
	var role_result: Dictionary = compiler.add_role_from_template(
		source,
		_selected_metadata(guide_template),
		role_id,
		_next_class_id(role_id),
		role_name
	)
	if not role_result.ok:
		_set_status(_t("army.error.character_not_added", {"detail": _diagnostic_detail(role_result)}), true)
		return
	var candidate_value: Variant = JSON.parse_string(str(role_result.source))
	if not candidate_value is Dictionary:
		_set_status(_t("army.error.generated_role_unreadable"), true)
		return
	var candidate: Dictionary = candidate_value
	var selected_weapon_id := _selected_metadata(guide_weapon)
	for value: Variant in candidate.get("unitTypes", []):
		if not value is Dictionary or str(value.get("id", "")) != role_id:
			continue
		value["characterStyleId"] = _selected_metadata(guide_style)
		value["characterFigureId"] = _selected_metadata(guide_figure)
		var side_id := _selected_metadata(guide_side)
		if side_id.is_empty():
			value.erase("factionId")
		else:
			value["factionId"] = side_id
		break
	var candidate_source := JSON.stringify(_integer_numbers(candidate), "  ", true) + "\n"
	var checked: Dictionary = compiler.compile_source_json(candidate_source)
	if not checked.ok:
		_set_status(_t("army.error.character_not_added", {"detail": _diagnostic_detail(checked)}), true)
		return
	var campaign := _current_campaign()
	var member_id := _next_member_id()
	var member_result: Dictionary = compiler.add_campaign_member(
		candidate_source,
		str(campaign.get("id", "")),
		_selected_metadata(guide_join),
		member_id,
		character_name,
		role_id
	)
	if not member_result.ok:
		_set_status(_t("army.error.character_not_added", {"detail": _diagnostic_detail(member_result)}), true)
		return
	var rules := {
		"startingWeaponIds": [] if selected_weapon_id.is_empty() else [selected_weapon_id],
		"defeatPolicy": _selected_metadata(guide_defeat),
	}
	if not project.get("weaponTypes", []).is_empty():
		rules["weaponAffinityTypeIds"] = guide_affinity_ids.duplicate()
	var personal: Dictionary = compiler.set_campaign_member_rules(
		str(member_result.source), str(campaign.get("id", "")), member_id, JSON.stringify(rules)
	)
	if not personal.ok:
		_set_status(_t("army.error.character_not_added", {"detail": _diagnostic_detail(personal)}), true)
		return
	member_result = personal
	_push_history(undo_stack, source)
	redo_stack.clear()
	source = str(member_result.source)
	dirty = source != saved_source
	_read_source()
	_collect_members()
	for index in members.size():
		if str(members[index].get("id", "")) == member_id:
			member_index = index
			break
	guide_layer.visible = false
	add_layer.visible = false
	_refresh_members()
	_update_actions()
	_set_status(_t("army.status.guided_added", {"name": character_name.to_upper()}), false)
	member_select.grab_focus()


func _weapon_by_id(identity: String) -> Dictionary:
	for value: Variant in project.get("weapons", []):
		if value is Dictionary and str(value.get("id", "")) == identity:
			return value
	return {}


func _open_new_role() -> void:
	if project.get("unitTypes", []).is_empty():
		_set_status(_t("army.error.copy_role_first"), true)
		return
	var preferred := _selected_metadata(add_role)
	new_role_name.text = "New Role"
	new_role_template.clear()
	for value: Variant in project.get("unitTypes", []):
		if not value is Dictionary:
			continue
		new_role_template.add_item(str(value.get("name", value.get("id", _t("army.fallback.role")))))
		new_role_template.set_item_metadata(
			new_role_template.item_count - 1, str(value.get("id", ""))
		)
	_select_metadata(new_role_template, preferred)
	new_role_layer.visible = true
	new_role_name.grab_focus()
	new_role_name.select_all()


func _close_new_role() -> void:
	new_role_layer.visible = false
	add_role.grab_focus()


func _next_role_id() -> String:
	var used: Array[String] = []
	for value: Variant in project.get("unitTypes", []):
		if value is Dictionary:
			used.append(str(value.get("id", "")))
	var sequence := 1
	while used.has("role_%d" % sequence):
		sequence += 1
	return "role_%d" % sequence


func _next_class_id(role_id: String) -> String:
	var used: Array[String] = []
	for value: Variant in project.get("classes", []):
		if value is Dictionary:
			used.append(str(value.get("id", "")))
	var candidate := "%s_baseline" % role_id
	var sequence := 2
	while used.has(candidate):
		candidate = "%s_baseline_%d" % [role_id, sequence]
		sequence += 1
	return candidate


func _create_role() -> void:
	var name := new_role_name.text.strip_edges()
	if name.is_empty() or new_role_template.selected < 0:
		_set_status(_t("army.error.role_required"), true)
		return
	var role_id := _next_role_id()
	var updated: Dictionary = compiler.add_role_from_template(
		source,
		_selected_metadata(new_role_template),
		role_id,
		_next_class_id(role_id),
		name
	)
	if not updated.ok:
		_set_status(_t("army.error.role_not_added", {"detail": _diagnostic_detail(updated)}), true)
		return
	_push_history(undo_stack, source)
	redo_stack.clear()
	source = str(updated.source)
	dirty = source != saved_source
	_read_source()
	_populate_add_roles(role_id)
	new_role_layer.visible = false
	_update_actions()
	_set_status(_t("army.status.role_added", {"name": name.to_upper()}), false)
	add_role.grab_focus()


func _next_member_id() -> String:
	var used: Array[String] = []
	for member: Dictionary in members:
		used.append(str(member.get("id", "")))
	var sequence := 1
	while used.has("member_%d" % sequence):
		sequence += 1
	return "member_%d" % sequence


func _create_member() -> void:
	var name := add_name.text.strip_edges()
	if name.is_empty() or add_role.selected < 0 or add_join.selected < 0:
		_set_status(_t("army.error.member_required"), true)
		return
	var campaign := _current_campaign()
	var member_id := _next_member_id()
	var updated: Dictionary = compiler.add_campaign_member(
		source,
		str(campaign.get("id", "")),
		str(add_join.get_item_metadata(add_join.selected)),
		member_id,
		name,
		str(add_role.get_item_metadata(add_role.selected))
	)
	if not updated.ok:
		_set_status(_t("army.error.character_not_added", {"detail": _diagnostic_detail(updated)}), true)
		return
	_push_history(undo_stack, source)
	redo_stack.clear()
	source = str(updated.source)
	dirty = source != saved_source
	_read_source()
	_collect_members()
	for index in members.size():
		if str(members[index].id) == member_id:
			member_index = index
			break
	add_layer.visible = false
	_refresh_members()
	_set_status(_t("army.status.member_added", {"name": name.to_upper()}), false)
	member_select.grab_focus()


func _undo() -> void:
	if form_dirty:
		form_dirty = false
		_refresh_member()
		_set_status(_t("army.status.undo"), false)
		return
	if undo_stack.is_empty():
		return
	var selected_campaign_id := str(_current_campaign().get("id", ""))
	var selected_member_id := str(_current_member().get("id", ""))
	var role_was_visible := role_layer != null and role_layer.visible
	_push_history(redo_stack, source)
	source = undo_stack.pop_back()
	dirty = source != saved_source
	_read_source()
	CreatorContext.choose_campaign(selected_campaign_id)
	_refresh_campaigns(selected_member_id)
	if role_was_visible and not _current_member().is_empty():
		role_unit_type_id = str(_current_member().get("unitTypeId", ""))
		_refresh_role_layer()
	_set_status(_t("army.status.undo"), false)


func _redo() -> void:
	if form_dirty:
		_set_status(_t("army.error.redo_dirty_name"), true)
		return
	if redo_stack.is_empty():
		return
	var selected_campaign_id := str(_current_campaign().get("id", ""))
	var selected_member_id := str(_current_member().get("id", ""))
	var role_was_visible := role_layer != null and role_layer.visible
	_push_history(undo_stack, source)
	source = redo_stack.pop_back()
	dirty = source != saved_source
	_read_source()
	CreatorContext.choose_campaign(selected_campaign_id)
	_refresh_campaigns(selected_member_id)
	if role_was_visible and not _current_member().is_empty():
		role_unit_type_id = str(_current_member().get("unitTypeId", ""))
		_refresh_role_layer()
	_set_status(_t("army.status.redo"), false)


func _push_history(stack: Array[String], value: String) -> void:
	stack.append(value)
	if stack.size() > HISTORY_LIMIT:
		stack.pop_front()


func _save() -> bool:
	if not _commit_visible_member(false):
		return false
	var saved: Dictionary = library.save_source(project_id, source)
	if not saved.ok:
		_set_status(_t("army.error.save", {"message": saved.message}), true)
		return false
	saved_source = source
	dirty = false
	discard_armed_until = 0
	_set_status(_t("army.status.saved"), false)
	_update_actions()
	return true


func _play_draft() -> void:
	if not _commit_visible_member(false):
		return
	var compiled: Dictionary = compiler.compile_source_json(source)
	if not compiled.ok:
		_set_status(_t("army.error.not_playable", {"detail": _diagnostic_detail(compiled)}), true)
		return
	var campaign := _current_campaign()
	if campaign.is_empty():
		_set_status(_t("army.error.play_needs_campaign"), true)
		return
	var players := int(preview_player_select.get_selected_metadata())
	var guidance := CampaignReadiness.guidance(campaign, players, _t)
	if not guidance.is_empty():
		_set_status(guidance, true)
		return
	if dirty and not _save():
		return
	CreatorContext.member_id = str(_current_member().get("id", ""))
	LaunchContext.stage_package(
		compiled.package, str(campaign.get("id", "")), true,
		players,
		"res://army_editor.tscn", str(campaign.get("name", ""))
	)
	get_tree().change_scene_to_file("res://main.tscn")


func _refresh_preview_players() -> void:
	if preview_player_select == null:
		return
	var previous := int(preview_player_select.get_selected_metadata()) if preview_player_select.selected >= 0 else 1
	preview_player_select.clear()
	var mode := str(_current_campaign().get("playerMode", "one"))
	for players: int in [1, 2]:
		if (mode == "one" and players == 2) or (mode == "two" and players == 1):
			continue
		preview_player_select.add_item(_t("translations.preview.player_count", {"count": players}))
		preview_player_select.set_item_metadata(preview_player_select.item_count - 1, players)
		if players == previous:
			preview_player_select.select(preview_player_select.item_count - 1)
	preview_player_select.disabled = preview_player_select.item_count <= 1


func _request_maps() -> void:
	_request_leave("maps")


func _request_projects() -> void:
	_request_leave("projects")


func _request_leave(destination: String) -> void:
	if not _commit_visible_member(false):
		return
	if CreatorContext.guided_workflow:
		if dirty and not _save():
			return
		CreatorContext.member_id = str(_current_member().get("id", ""))
		get_tree().change_scene_to_file("res://first_battle.tscn")
		return
	if destination == "maps" and dirty and not _save():
		return
	if destination == "projects" and dirty and Time.get_ticks_msec() > discard_armed_until:
		discard_armed_until = Time.get_ticks_msec() + 3500
		_set_status(_t("army.error.unsaved_changes"), true)
		return
	if destination == "maps":
		get_tree().change_scene_to_file("res://map_editor.tscn")
	else:
		if dirty and OS.has_feature("android"):
			library.discard_editor_draft(project_id)
		CreatorContext.hub_action = ""
		CreatorContext.hub_return_scene = ""
		get_tree().change_scene_to_file("res://creator.tscn")


func _open_more() -> void:
	more_layer.visible = true
	_update_actions()
	(redo_button if not redo_button.disabled else more_gear_button).grab_focus()


func _close_more() -> void:
	more_layer.visible = false
	member_select.grab_focus() if not member_select.disabled else add_button.grab_focus()


func _more_redo() -> void:
	more_layer.visible = false
	_redo()


func _more_gear() -> void:
	more_layer.visible = false
	if not _commit_visible_member(false):
		return
	if dirty and not _save():
		return
	get_tree().change_scene_to_file("res://gear_editor.tscn")


func _more_projects() -> void:
	more_layer.visible = false
	_request_projects()


func _diagnostic_detail(result: Dictionary) -> String:
	var diagnostics: Array = result.get("diagnostics", [])
	if diagnostics.is_empty() or not diagnostics[0] is Dictionary:
		return _t("army.error.project_incomplete")
	var detail := str(diagnostics[0].get("detail", ""))
	return detail.to_upper() if not detail.is_empty() else str(
		diagnostics[0].get("code", _t("army.error.project_incomplete"))
	).replace("_", " ").to_upper()


func _update_actions() -> void:
	save_button.disabled = not dirty and not form_dirty
	undo_button.disabled = undo_stack.is_empty() and not form_dirty
	redo_button.disabled = redo_stack.is_empty() or form_dirty
	play_button.disabled = campaigns.is_empty()
	add_button.disabled = campaigns.is_empty() or project.get("unitTypes", []).is_empty()
	customize_button.disabled = members.is_empty()
	role_button.disabled = members.is_empty()
	loadout_button.disabled = members.is_empty() or (
		project.get("weapons", []).is_empty()
		and project.get("items", []).is_empty()
		and project.get("abilities", []).is_empty()
	)
	supplies_button.disabled = (
		campaigns.is_empty()
		or (project.get("items", []).is_empty() and project.get("weapons", []).is_empty())
	)


func _build_interface() -> void:
	set_meta("mobile_editor_root", true)
	_fit_mobile_canvas()
	var background := ColorRect.new()
	background.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	background.color = Color("07111b")
	background.mouse_filter = Control.MOUSE_FILTER_IGNORE
	add_child(background)
	title_label = _label(_t("army.heading"), 24, Color("e6b86d"))
	title_label.position = Vector2(80, 42)
	title_label.size = Vector2(1760, 42)
	add_child(title_label)
	var subtitle := _label(
		_t("army.subtitle"),
		34, Color("f2f7f9")
	)
	subtitle.set_meta("mobile_editor_subtitle", true)
	subtitle.position = Vector2(80, 84)
	subtitle.size = Vector2(1760, 54)
	add_child(subtitle)
	var toolbar := HBoxContainer.new()
	toolbar.set_meta("mobile_editor_toolbar", true)
	toolbar.position = Vector2(80, 148)
	toolbar.size = Vector2(1760, 62)
	toolbar.add_theme_constant_override("separation", 12)
	add_child(toolbar)
	save_button = _button(_t("army.save"), 260, 58)
	save_button.pressed.connect(_save)
	toolbar.add_child(save_button)
	undo_button = _button(_t("army.undo"), 170, 58)
	undo_button.pressed.connect(_undo)
	toolbar.add_child(undo_button)
	preview_player_select = OptionButton.new()
	preview_player_select.custom_minimum_size = Vector2(120, 58)
	preview_player_select.tooltip_text = _t("translations.preview.players")
	toolbar.add_child(preview_player_select)
	play_button = _button(_t("army.test"), 270, 58)
	play_button.tooltip_text = _t("army.test_tooltip")
	play_button.pressed.connect(_play_draft)
	toolbar.add_child(play_button)
	var map_button := _button(_t("first_battle.back" if CreatorContext.guided_workflow else "army.back_map"), 230, 58)
	map_button.tooltip_text = _t("army.back_map_tooltip")
	map_button.pressed.connect(_request_maps)
	toolbar.add_child(map_button)
	var more_button := _button(_t("army.more"), 190, 58)
	more_button.pressed.connect(_open_more)
	toolbar.add_child(more_button)

	var list_panel := PanelContainer.new()
	list_panel.set_meta("mobile_editor_body", true)
	list_panel.position = Vector2(80, 232)
	list_panel.size = Vector2(590, 720)
	list_panel.set_meta("mobile_editor_bottom", list_panel.position.y + list_panel.size.y)
	list_panel.add_theme_stylebox_override(
		"panel", _panel(Color("0c1d29"), 18, Color(0.72, 0.48, 0.24, 0.52))
	)
	add_child(list_panel)
	var list_column := VBoxContainer.new()
	list_column.add_theme_constant_override("separation", 16)
	list_panel.add_child(list_column)
	list_column.add_child(_label(_t("army.campaign"), 16, Color("e6b86d")))
	campaign_select = OptionButton.new()
	campaign_select.custom_minimum_size = Vector2(510, 60)
	campaign_select.add_theme_font_size_override("font_size", 19)
	campaign_select.item_selected.connect(_select_campaign)
	list_column.add_child(campaign_select)
	list_column.add_child(_label(_t("army.character"), 16, Color("e6b86d")))
	member_filter = LineEdit.new()
	member_filter.custom_minimum_size = Vector2(510, 52)
	member_filter.add_theme_font_size_override("font_size", 18)
	member_filter.placeholder_text = _t("army.search")
	member_filter.clear_button_enabled = true
	member_filter.text_changed.connect(_filter_members)
	list_column.add_child(member_filter)
	member_select = OptionButton.new()
	member_select.custom_minimum_size = Vector2(510, 66)
	member_select.add_theme_font_size_override("font_size", 19)
	member_select.item_selected.connect(_select_member)
	list_column.add_child(member_select)
	add_button = _button(_t("army.add_character"), 510, 60)
	add_button.pressed.connect(_open_add)
	list_column.add_child(add_button)
	supplies_button = _button(_t("army.supply.open"), 510, 60)
	supplies_button.tooltip_text = _t("army.supply.open_tooltip")
	supplies_button.pressed.connect(_open_supplies)
	list_column.add_child(supplies_button)
	var guidance := _label(
		_t("army.guidance"),
		19, Color("a9bdc9")
	)
	guidance.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	guidance.custom_minimum_size.y = 120
	list_column.add_child(guidance)

	var editor_panel := PanelContainer.new()
	editor_panel.set_meta("mobile_editor_body", true)
	editor_panel.position = Vector2(700, 232)
	editor_panel.size = Vector2(1140, 720)
	editor_panel.set_meta("mobile_editor_bottom", editor_panel.position.y + editor_panel.size.y)
	editor_panel.add_theme_stylebox_override(
		"panel", _panel(Color("091721"), 18, Color(0.72, 0.48, 0.24, 0.42))
	)
	add_child(editor_panel)
	editor_column = VBoxContainer.new()
	editor_column.add_theme_constant_override("separation", 14)
	editor_panel.add_child(editor_column)
	var preview := Control.new()
	preview.custom_minimum_size = Vector2(1050, 330)
	editor_column.add_child(preview)
	var wash := ColorRect.new()
	wash.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	wash.color = Color("090d1b")
	wash.mouse_filter = Control.MOUSE_FILTER_IGNORE
	preview.add_child(wash)
	portrait = TextureRect.new()
	portrait.position = Vector2(390, 10)
	portrait.size = Vector2(270, 265)
	portrait.expand_mode = TextureRect.EXPAND_IGNORE_SIZE
	portrait.stretch_mode = TextureRect.STRETCH_KEEP_ASPECT_CENTERED
	portrait.texture_filter = CanvasItem.TEXTURE_FILTER_NEAREST
	preview.add_child(portrait)
	preview_label = _label(_t("army.character"), 18, Color("f2f7f9"))
	preview_label.position = Vector2(20, 282)
	preview_label.size = Vector2(1010, 36)
	preview_label.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	preview.add_child(preview_label)
	editor_column.add_child(_label(_t("army.character_name"), 16, Color("e6b86d")))
	name_input = LineEdit.new()
	name_input.max_length = 160
	name_input.custom_minimum_size = Vector2(1050, 64)
	name_input.add_theme_font_size_override("font_size", 23)
	name_input.text_changed.connect(_mark_form_dirty)
	editor_column.add_child(name_input)
	player_nameable_toggle = CheckButton.new()
	player_nameable_toggle.text = _t("army.player_nameable")
	player_nameable_toggle.custom_minimum_size = Vector2(1050, 46)
	player_nameable_toggle.add_theme_font_size_override("font_size", 18)
	player_nameable_toggle.tooltip_text = _t("army.player_nameable_tooltip")
	player_nameable_toggle.toggled.connect(_set_player_nameable)
	editor_column.add_child(player_nameable_toggle)
	var role_row := HBoxContainer.new()
	role_row.add_theme_constant_override("separation", 10)
	editor_column.add_child(role_row)
	role_icon = TextureRect.new()
	role_icon.custom_minimum_size = Vector2(32, 32)
	role_icon.expand_mode = TextureRect.EXPAND_IGNORE_SIZE
	role_icon.stretch_mode = TextureRect.STRETCH_KEEP_ASPECT_CENTERED
	role_icon.texture_filter = CanvasItem.TEXTURE_FILTER_LINEAR_WITH_MIPMAPS
	role_icon.mouse_filter = Control.MOUSE_FILTER_IGNORE
	role_icon.hide()
	role_row.add_child(role_icon)
	role_label = _label(_t("army.kind.role"), 22, Color("f2f7f9"))
	role_row.add_child(role_label)
	join_label = _label(_t("army.joins"), 20, Color("72e08f"))
	editor_column.add_child(join_label)
	var role_actions := BoxContainer.new()
	role_actions.set_meta("mobile_wrap_actions", true)
	role_actions.add_theme_constant_override("separation", 14)
	editor_column.add_child(role_actions)
	customize_button = _button(_t("army.hero.open"), 250, 56)
	customize_button.pressed.connect(_open_modifiers)
	role_actions.add_child(customize_button)
	role_button = _button(_t("army.role.open"), 250, 56)
	role_button.tooltip_text = _t("army.role.open_tooltip")
	role_button.pressed.connect(_open_role)
	role_actions.add_child(role_button)
	loadout_button = _button(_t("army.loadout.open"), 250, 56)
	loadout_button.tooltip_text = _t("army.loadout.open_tooltip")
	loadout_button.pressed.connect(_open_loadout)
	role_actions.add_child(loadout_button)
	personal_button = _button(_t("inventory.hero_choices"), 250, 56)
	personal_button.pressed.connect(_open_personal_rules)
	role_actions.add_child(personal_button)
	var all_roles_row := HBoxContainer.new()
	all_roles_row.add_theme_constant_override("separation", 10)
	editor_column.add_child(all_roles_row)
	all_roles_select = OptionButton.new()
	all_roles_select.custom_minimum_size = Vector2(560, 48)
	all_roles_select.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	all_roles_select.add_theme_font_size_override("font_size", 17)
	all_roles_select.tooltip_text = "Browse and tune any hero, enemy, or extra role in the project."
	all_roles_row.add_child(all_roles_select)
	tune_any_role_button = _button("TUNE ANY ROLE", 240, 48)
	tune_any_role_button.pressed.connect(_open_selected_any_role)
	all_roles_row.add_child(tune_any_role_button)
	var role_note := _label(
		_t("army.role_note"),
		17, Color("718896")
	)
	role_note.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	editor_column.add_child(role_note)

	empty_label = _label(_t("army.member.empty_help"), 24, Color("718896"))
	empty_label.position = Vector2(770, 500)
	empty_label.size = Vector2(990, 120)
	empty_label.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	add_child(empty_label)
	status_label = _label(_t("army.opening"), 17, Color("a9bdc9"))
	status_label.position = Vector2(82, 980)
	status_label.size = Vector2(1750, 54)
	add_child(status_label)
	_build_modifier_layer()
	_build_more_layer()
	_build_add_layer()
	_build_new_role_layer()
	_build_guided_character_layer()
	_build_personal_rules_layer()
	_build_supply_layer()
	_build_role_layer()
	_build_side_layer()
	_build_growth_layer()
	_build_loadout_layer()
	_build_dependency_layer()
	inventory_editor = InventoryEditor.new()
	add_child(inventory_editor)
	inventory_editor.setup(self)
	inventory_editor.edited.connect(_accept_inventory_edit)
	role_matchups_editor = RoleMatchupsEditor.new()
	add_child(role_matchups_editor)
	role_matchups_editor.setup(self)
	starting_stats_editor = StartingStatsEditor.new()
	add_child(starting_stats_editor)
	starting_stats_editor.setup(self)


func _build_modifier_layer() -> void:
	modifier_layer = Control.new()
	modifier_layer.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	modifier_layer.visible = false
	modifier_layer.z_index = 45
	add_child(modifier_layer)
	var shade := ColorRect.new()
	shade.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	shade.color = Color(0.003, 0.008, 0.014, 0.94)
	shade.mouse_filter = Control.MOUSE_FILTER_STOP
	modifier_layer.add_child(shade)
	var panel := PanelContainer.new()
	panel.position = Vector2(280, 80)
	panel.size = Vector2(1360, 920)
	panel.add_theme_stylebox_override(
		"panel", _panel(Color("0a1823"), 24, Color(0.72, 0.48, 0.24, 0.72))
	)
	modifier_layer.add_child(panel)
	var column := VBoxContainer.new()
	column.add_theme_constant_override("separation", 12)
	panel.add_child(column)
	column.add_child(_label(_t("army.hero.open"), 18, Color("e6b86d")))
	column.add_child(_label(_t("army.hero.title_prompt"), 32, Color("f2f7f9")))
	modifier_role_label = _label(_t("army.hero.default_title"), 18, Color("69d9ff"))
	column.add_child(modifier_role_label)
	var explanation := _label(
		_t("army.hero.help"),
		17, Color("a9bdc9")
	)
	explanation.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	explanation.custom_minimum_size.y = 58
	column.add_child(explanation)
	var modifiers := GridContainer.new()
	modifiers.columns = 2
	modifiers.set_meta("mobile_fit_columns", true)
	modifiers.add_theme_constant_override("h_separation", 28)
	modifiers.add_theme_constant_override("v_separation", 10)
	column.add_child(modifiers)
	for index in HERO_MODIFIERS.size():
		var option: Dictionary = HERO_MODIFIERS[index]
		var key := str(option.key)
		var row := BoxContainer.new()
		row.set_meta("mobile_wrap_actions", true)
		row.custom_minimum_size = Vector2(630, 64)
		row.add_theme_constant_override("separation", 8)
		modifiers.add_child(row)
		var name_label := _label(_stat_label(key), 16, Color("e6b86d"))
		name_label.custom_minimum_size = Vector2(165, 54)
		name_label.vertical_alignment = VERTICAL_ALIGNMENT_CENTER
		row.add_child(name_label)
		var controls := HBoxContainer.new()
		controls.add_theme_constant_override("separation", 8)
		row.add_child(controls)
		var minus := _button("−", 66, 54)
		minus.pressed.connect(_adjust_modifier.bind(key, -1))
		controls.add_child(minus)
		var value_label := _label(_t("army.hero.role_default"), 16, Color("f2f7f9"))
		value_label.custom_minimum_size = Vector2(255, 54)
		value_label.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
		value_label.vertical_alignment = VERTICAL_ALIGNMENT_CENTER
		controls.add_child(value_label)
		modifier_value_labels[key] = value_label
		var plus := _button("+", 66, 54)
		plus.pressed.connect(_adjust_modifier.bind(key, 1))
		controls.add_child(plus)
		if index == 0:
			first_modifier_button = plus
	var footer := _label(
		_t("army.hero.footer"),
		16, Color("718896")
	)
	footer.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	footer.custom_minimum_size.y = 58
	column.add_child(footer)
	modifier_done_button = _button(_t("army.done"), 260, 62)
	modifier_done_button.pressed.connect(_close_modifiers)
	column.add_child(modifier_done_button)


func _build_more_layer() -> void:
	more_layer = Control.new()
	more_layer.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	more_layer.visible = false
	more_layer.z_index = 40
	add_child(more_layer)
	var shade := ColorRect.new()
	shade.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	shade.color = Color(0.003, 0.008, 0.014, 0.9)
	shade.mouse_filter = Control.MOUSE_FILTER_STOP
	more_layer.add_child(shade)
	var panel := PanelContainer.new()
	panel.position = Vector2(570, 280)
	panel.size = Vector2(780, 520)
	panel.add_theme_stylebox_override(
		"panel", _panel(Color("0a1823"), 24, Color(0.72, 0.48, 0.24, 0.72))
	)
	more_layer.add_child(panel)
	var column := VBoxContainer.new()
	column.add_theme_constant_override("separation", 16)
	panel.add_child(column)
	column.add_child(_label(_t("army.more.heading"), 18, Color("e6b86d")))
	column.add_child(_label(_t("army.more.subtitle"), 30, Color("f2f7f9")))
	redo_button = _button(_t("army.redo"), 680, 66)
	redo_button.pressed.connect(_more_redo)
	column.add_child(redo_button)
	more_gear_button = _button(_t("army.more.gear"), 680, 66)
	more_gear_button.tooltip_text = _t("army.more.gear_tooltip")
	more_gear_button.pressed.connect(_more_gear)
	column.add_child(more_gear_button)
	more_projects_button = _button(_t("army.more.projects"), 680, 66)
	more_projects_button.pressed.connect(_more_projects)
	column.add_child(more_projects_button)
	var back := _button(_t("army.back"), 680, 66)
	back.pressed.connect(_close_more)
	column.add_child(back)


func _build_add_layer() -> void:
	add_layer = Control.new()
	add_layer.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	add_layer.visible = false
	add_layer.z_index = 50
	add_child(add_layer)
	var shade := ColorRect.new()
	shade.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	shade.color = Color(0.003, 0.008, 0.014, 0.92)
	shade.mouse_filter = Control.MOUSE_FILTER_STOP
	add_layer.add_child(shade)
	var panel := PanelContainer.new()
	panel.position = Vector2(360, 145)
	panel.size = Vector2(1200, 790)
	panel.add_theme_stylebox_override(
		"panel", _panel(Color("0a1823"), 24, Color(0.72, 0.48, 0.24, 0.72))
	)
	add_layer.add_child(panel)
	var column := VBoxContainer.new()
	column.add_theme_constant_override("separation", 16)
	panel.add_child(column)
	column.add_child(_label(_t("army.add.heading"), 18, Color("e6b86d")))
	column.add_child(_label(_t("army.add.title"), 32, Color("f2f7f9")))
	column.add_child(_label(_t("army.character_name"), 15, Color("69d9ff")))
	add_name = LineEdit.new()
	add_name.max_length = 160
	add_name.custom_minimum_size = Vector2(1100, 62)
	add_name.add_theme_font_size_override("font_size", 22)
	column.add_child(add_name)
	column.add_child(_label(_t("army.kind.role"), 15, Color("69d9ff")))
	add_role = OptionButton.new()
	add_role.custom_minimum_size = Vector2(1100, 62)
	add_role.add_theme_font_size_override("font_size", 20)
	column.add_child(add_role)
	new_role_button = _button(_t("army.new_role.open"), 1100, 56)
	new_role_button.tooltip_text = _t("army.new_role.open_tooltip")
	new_role_button.pressed.connect(_open_new_role)
	column.add_child(new_role_button)
	var guided_button := _button(_t("army.guide.open"), 1100, 56)
	guided_button.tooltip_text = _t("army.guide.open_tooltip")
	guided_button.pressed.connect(_open_guided_character)
	column.add_child(guided_button)
	column.add_child(_label(_t("army.add.join"), 15, Color("69d9ff")))
	add_join = OptionButton.new()
	add_join.custom_minimum_size = Vector2(1100, 62)
	add_join.add_theme_font_size_override("font_size", 20)
	column.add_child(add_join)
	var guidance := _label(
		_t("army.add.help"),
		17, Color("a9bdc9")
	)
	guidance.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	guidance.custom_minimum_size.y = 70
	column.add_child(guidance)
	var actions := BoxContainer.new()
	actions.set_meta("mobile_wrap_actions", true)
	actions.add_theme_constant_override("separation", 14)
	column.add_child(actions)
	create_button = _button(_t("army.add.create"), 340, 66)
	create_button.pressed.connect(_create_member)
	actions.add_child(create_button)
	var back := _button(_t("army.back"), 230, 66)
	back.pressed.connect(_close_add)
	actions.add_child(back)


func _build_new_role_layer() -> void:
	new_role_layer = Control.new()
	new_role_layer.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	new_role_layer.visible = false
	new_role_layer.z_index = 60
	add_child(new_role_layer)
	var shade := ColorRect.new()
	shade.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	shade.color = Color(0.003, 0.008, 0.014, 0.95)
	shade.mouse_filter = Control.MOUSE_FILTER_STOP
	new_role_layer.add_child(shade)
	var panel := PanelContainer.new()
	panel.position = Vector2(370, 175)
	panel.size = Vector2(1180, 730)
	panel.add_theme_stylebox_override(
		"panel", _panel(Color("0a1823"), 24, Color(0.41, 0.85, 1.0, 0.72))
	)
	new_role_layer.add_child(panel)
	var column := VBoxContainer.new()
	column.add_theme_constant_override("separation", 16)
	panel.add_child(column)
	column.add_child(_label(_t("army.new_role.heading"), 18, Color("69d9ff")))
	column.add_child(_label(_t("army.new_role.title"), 32, Color("f2f7f9")))
	var explanation := _label(
		_t("army.new_role.help"),
		17, Color("a9bdc9")
	)
	explanation.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	explanation.custom_minimum_size.y = 64
	column.add_child(explanation)
	column.add_child(_label(_t("army.new_role.name"), 15, Color("69d9ff")))
	new_role_name = LineEdit.new()
	new_role_name.max_length = 160
	new_role_name.custom_minimum_size = Vector2(1080, 62)
	new_role_name.add_theme_font_size_override("font_size", 22)
	new_role_name.text_submitted.connect(_create_role_from_text)
	column.add_child(new_role_name)
	column.add_child(_label(_t("army.new_role.template"), 15, Color("69d9ff")))
	new_role_template = OptionButton.new()
	new_role_template.custom_minimum_size = Vector2(1080, 62)
	new_role_template.add_theme_font_size_override("font_size", 20)
	column.add_child(new_role_template)
	var guidance := _label(
		_t("army.new_role.portable"),
		16, Color("72e08f")
	)
	guidance.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	guidance.custom_minimum_size.y = 48
	column.add_child(guidance)
	var actions := BoxContainer.new()
	actions.set_meta("mobile_wrap_actions", true)
	actions.add_theme_constant_override("separation", 14)
	column.add_child(actions)
	new_role_create_button = _button(_t("army.new_role.create"), 340, 66)
	new_role_create_button.pressed.connect(_create_role)
	actions.add_child(new_role_create_button)
	var back := _button(_t("army.back"), 230, 66)
	back.pressed.connect(_close_new_role)
	actions.add_child(back)


func _create_role_from_text(_value: String) -> void:
	_create_role()


func _build_guided_character_layer() -> void:
	guide_layer = Control.new()
	guide_layer.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	guide_layer.visible = false
	guide_layer.z_index = 70
	add_child(guide_layer)
	var shade := ColorRect.new()
	shade.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	shade.color = Color(0.003, 0.008, 0.014, 0.97)
	shade.mouse_filter = Control.MOUSE_FILTER_STOP
	guide_layer.add_child(shade)
	var panel := PanelContainer.new()
	panel.position = Vector2(245, 65)
	panel.size = Vector2(1430, 950)
	panel.add_theme_stylebox_override(
		"panel", _panel(Color("0a1823"), 24, Color("72e08f"))
	)
	guide_layer.add_child(panel)
	var scroll := ScrollContainer.new()
	scroll.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	scroll.size_flags_vertical = Control.SIZE_EXPAND_FILL
	panel.add_child(scroll)
	var column := VBoxContainer.new()
	column.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	column.add_theme_constant_override("separation", 12)
	scroll.add_child(column)
	column.add_child(_label(_t("army.guide.heading"), 19, Color("72e08f")))
	column.add_child(_label(_t("army.guide.title"), 30, Color("f2f7f9")))
	var explanation := _label(
		_t("army.guide.help"),
		16, Color("a9bdc9")
	)
	explanation.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	explanation.custom_minimum_size.y = 48
	column.add_child(explanation)
	var columns := BoxContainer.new()
	columns.set_meta("mobile_wrap_actions", true)
	columns.add_theme_constant_override("separation", 18)
	columns.size_flags_vertical = Control.SIZE_EXPAND_FILL
	column.add_child(columns)
	var identity := VBoxContainer.new()
	identity.custom_minimum_size = Vector2(670, 0)
	identity.add_theme_constant_override("separation", 9)
	columns.add_child(identity)
	identity.add_child(_label(_t("army.character_name"), 14, Color("69d9ff")))
	guide_name = _guide_line_edit()
	guide_name.text_changed.connect(_refresh_guide_feedback)
	identity.add_child(guide_name)
	identity.add_child(_label(_t("army.guide.role_name"), 14, Color("69d9ff")))
	guide_role_name = _guide_line_edit()
	guide_role_name.text_changed.connect(_refresh_guide_feedback)
	identity.add_child(guide_role_name)
	identity.add_child(_label(_t("army.guide.template"), 14, Color("69d9ff")))
	guide_template = _guide_option()
	guide_template.item_selected.connect(_apply_guide_template_defaults)
	identity.add_child(guide_template)
	identity.add_child(_label(_t("army.kind.side"), 14, Color("69d9ff")))
	guide_side = _guide_option()
	identity.add_child(guide_side)
	identity.add_child(_label(_t("army.add.join"), 14, Color("69d9ff")))
	guide_join = _guide_option()
	identity.add_child(guide_join)
	var presentation := VBoxContainer.new()
	presentation.custom_minimum_size = Vector2(670, 0)
	presentation.add_theme_constant_override("separation", 9)
	columns.add_child(presentation)
	presentation.add_child(_label(_t("army.guide.style"), 14, Color("e6b86d")))
	guide_style = _guide_option()
	presentation.add_child(guide_style)
	presentation.add_child(_label(_t("army.guide.body"), 14, Color("e6b86d")))
	guide_figure = _guide_option()
	presentation.add_child(guide_figure)
	presentation.add_child(_label(_t("army.guide.weapon"), 14, Color("e6b86d")))
	guide_weapon = _guide_option()
	guide_weapon.item_selected.connect(_ensure_guide_weapon_affinity)
	presentation.add_child(guide_weapon)
	guide_affinities = _multi_choice_button()
	presentation.add_child(guide_affinities)
	guide_defeat = _defeat_choice()
	presentation.add_child(guide_defeat)
	var weapon_note := _label(
		_t("army.guide.weapon_help"),
		15, Color("a9bdc9")
	)
	weapon_note.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	weapon_note.custom_minimum_size.y = 78
	presentation.add_child(weapon_note)
	guide_kit_label = _label("", 18, Color("72e08f"))
	guide_kit_label.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	presentation.add_child(guide_kit_label)
	var randomize := _button(_t("army.guide.random"), 670, 56)
	randomize.tooltip_text = _t("army.guide.random_tooltip")
	randomize.pressed.connect(_randomize_guided_character)
	presentation.add_child(randomize)
	var guidance := _label(
		_t("army.guide.undo_help"),
		15, Color("72e08f")
	)
	guidance.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	column.add_child(guidance)
	guide_feedback_label = _label("", 19, Color("ff7a83"))
	guide_feedback_label.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	guide_feedback_label.hide()
	column.add_child(guide_feedback_label)
	var actions := BoxContainer.new()
	actions.set_meta("mobile_wrap_actions", true)
	actions.add_theme_constant_override("separation", 14)
	column.add_child(actions)
	guide_create_button = _button(_t("army.guide.create"), 410, 64)
	guide_create_button.pressed.connect(_create_guided_character)
	actions.add_child(guide_create_button)
	var back := _button(_t("army.back"), 230, 64)
	back.pressed.connect(_close_guided_character)
	actions.add_child(back)


func _guide_line_edit() -> LineEdit:
	var input := LineEdit.new()
	input.max_length = 160
	input.custom_minimum_size = Vector2(670, 54)
	input.add_theme_font_size_override("font_size", 20)
	return input


func _guide_option() -> OptionButton:
	var option := OptionButton.new()
	option.custom_minimum_size = Vector2(670, 54)
	option.add_theme_font_size_override("font_size", 18)
	return option


func _build_supply_layer() -> void:
	supply_layer = Control.new()
	supply_layer.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	supply_layer.visible = false
	supply_layer.z_index = 50
	add_child(supply_layer)
	var shade := ColorRect.new()
	shade.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	shade.color = Color(0.003, 0.008, 0.014, 0.92)
	shade.mouse_filter = Control.MOUSE_FILTER_STOP
	supply_layer.add_child(shade)
	var panel := PanelContainer.new()
	panel.position = Vector2(360, 130)
	panel.size = Vector2(1200, 820)
	panel.add_theme_stylebox_override(
		"panel", _panel(Color("0a1823"), 24, Color(0.72, 0.48, 0.24, 0.72))
	)
	supply_layer.add_child(panel)
	var column := VBoxContainer.new()
	column.add_theme_constant_override("separation", 14)
	panel.add_child(column)
	column.add_child(_label(_t("army.supply.heading"), 18, Color("e6b86d")))
	column.add_child(_label(_t("army.supply.title"), 32, Color("f2f7f9")))
	var explanation := _label(
		_t("army.supply.help"),
		17, Color("a9bdc9")
	)
	explanation.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	explanation.custom_minimum_size.y = 54
	column.add_child(explanation)
	column.add_child(_label(_t("army.supply.when"), 15, Color("69d9ff")))
	supply_timing = OptionButton.new()
	supply_timing.custom_minimum_size = Vector2(1100, 60)
	supply_timing.add_theme_font_size_override("font_size", 20)
	supply_timing.item_selected.connect(_refresh_supply_value)
	column.add_child(supply_timing)
	column.add_child(_label(_t("army.supply.kind"), 15, Color("69d9ff")))
	supply_kind = OptionButton.new()
	supply_kind.custom_minimum_size = Vector2(1100, 60)
	supply_kind.add_theme_font_size_override("font_size", 20)
	supply_kind.item_selected.connect(_refresh_supply_assets)
	column.add_child(supply_kind)
	column.add_child(_label(_t("army.supply.choice"), 15, Color("69d9ff")))
	supply_asset = OptionButton.new()
	supply_asset.custom_minimum_size = Vector2(1100, 60)
	supply_asset.add_theme_font_size_override("font_size", 20)
	supply_asset.item_selected.connect(_refresh_supply_value)
	column.add_child(supply_asset)
	var quantity_row := BoxContainer.new()
	quantity_row.set_meta("mobile_wrap_actions", true)
	quantity_row.add_theme_constant_override("separation", 14)
	column.add_child(quantity_row)
	supply_minus_button = _button("−", 120, 64)
	supply_minus_button.pressed.connect(_adjust_supply.bind(-1))
	quantity_row.add_child(supply_minus_button)
	supply_value_label = _label(_t("army.supply.not_included"), 21, Color("f2f7f9"))
	supply_value_label.custom_minimum_size = Vector2(810, 64)
	supply_value_label.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	supply_value_label.vertical_alignment = VERTICAL_ALIGNMENT_CENTER
	quantity_row.add_child(supply_value_label)
	supply_plus_button = _button("+", 120, 64)
	supply_plus_button.pressed.connect(_adjust_supply.bind(1))
	quantity_row.add_child(supply_plus_button)
	var guidance := _label(
		_t("army.supply.footer"),
		16, Color("718896")
	)
	guidance.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	guidance.custom_minimum_size.y = 46
	column.add_child(guidance)
	clear_supplies_button = _button("CLEAR ALL SHARED SUPPLIES", 300, 64)
	clear_supplies_button.clip_text = true
	clear_supplies_button.tooltip_text = "Remove all starting store and chapter grants so this campaign can switch to Personal Packs."
	clear_supplies_button.pressed.connect(_clear_all_shared_supplies)
	column.add_child(clear_supplies_button)
	var done := _button(_t("army.done"), 300, 64)
	done.pressed.connect(_close_supplies)
	column.add_child(done)


func _build_role_layer() -> void:
	role_layer = Control.new()
	role_layer.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	role_layer.visible = false
	role_layer.z_index = 50
	add_child(role_layer)
	var shade := ColorRect.new()
	shade.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	shade.color = Color(0.003, 0.008, 0.014, 0.94)
	shade.mouse_filter = Control.MOUSE_FILTER_STOP
	role_layer.add_child(shade)
	var panel := PanelContainer.new()
	panel.position = Vector2(170, 55)
	panel.size = Vector2(1580, 930)
	panel.add_theme_stylebox_override(
		"panel", _panel(Color("0a1823"), 24, Color(0.72, 0.48, 0.24, 0.72))
	)
	role_layer.add_child(panel)
	var column := VBoxContainer.new()
	column.add_theme_constant_override("separation", 10)
	panel.add_child(column)
	column.add_child(_label(_t("army.role.open"), 18, Color("e6b86d")))
	role_title_label = _label(_t("army.kind.role"), 30, Color("f2f7f9"))
	column.add_child(role_title_label)
	role_scope_label = _label(_t("army.role.independent", {"count": 1}), 16, Color("72e08f"))
	column.add_child(role_scope_label)
	var side_row := BoxContainer.new()
	side_row.set_meta("mobile_wrap_actions", true)
	side_row.custom_minimum_size = Vector2(1480, 56)
	side_row.add_theme_constant_override("separation", 18)
	column.add_child(side_row)
	var side_label := _label(_t("army.role.default_side"), 16, Color("69d9ff"))
	side_label.custom_minimum_size = Vector2(300, 56)
	side_label.vertical_alignment = VERTICAL_ALIGNMENT_CENTER
	side_row.add_child(side_label)
	role_side = OptionButton.new()
	role_side.custom_minimum_size = Vector2(820, 56)
	role_side.add_theme_font_size_override("font_size", 19)
	role_side.item_selected.connect(_change_role_side)
	side_row.add_child(role_side)
	role_side_new_button = _button(_t("army.side.new"), 300, 56)
	role_side_new_button.tooltip_text = _t("army.side.new_tooltip")
	role_side_new_button.pressed.connect(_open_new_side)
	side_row.add_child(role_side_new_button)
	var movement_row := BoxContainer.new()
	movement_row.set_meta("mobile_wrap_actions", true)
	movement_row.custom_minimum_size = Vector2(1480, 56)
	movement_row.add_theme_constant_override("separation", 18)
	column.add_child(movement_row)
	var movement_label := _label(_t("army.role.movement"), 16, Color("69d9ff"))
	movement_label.custom_minimum_size = Vector2(300, 56)
	movement_label.vertical_alignment = VERTICAL_ALIGNMENT_CENTER
	movement_row.add_child(movement_label)
	role_movement = OptionButton.new()
	role_movement.custom_minimum_size = Vector2(1140, 56)
	role_movement.add_theme_font_size_override("font_size", 19)
	for choice: Dictionary in [
		{"id": "walk", "label": _t("army.movement.walk")},
		{"id": "water", "label": _t("army.movement.water")},
		{"id": "heights", "label": _t("army.movement.heights")},
		{"id": "water_heights", "label": _t("army.movement.water_heights")},
		{"id": "fly", "label": _t("army.movement.fly")},
	]:
		role_movement.add_item(str(choice.label))
		role_movement.set_item_metadata(role_movement.item_count - 1, choice.id)
	role_movement.item_selected.connect(_change_role_movement)
	movement_row.add_child(role_movement)
	var family_row := BoxContainer.new()
	family_row.set_meta("mobile_wrap_actions", true)
	family_row.custom_minimum_size = Vector2(1480, 56)
	family_row.add_theme_constant_override("separation", 18)
	column.add_child(family_row)
	var family_label := _label(_t("army.role.weapon_family"), 16, Color("69d9ff"))
	family_label.custom_minimum_size = Vector2(300, 56)
	family_label.vertical_alignment = VERTICAL_ALIGNMENT_CENTER
	family_row.add_child(family_label)
	role_family = OptionButton.new()
	role_family.custom_minimum_size = Vector2(760, 56)
	role_family.add_theme_font_size_override("font_size", 19)
	role_family.item_selected.connect(_refresh_role_family)
	family_row.add_child(role_family)
	role_family_toggle_button = _button(_t("army.role.allow_family"), 360, 56)
	role_family_toggle_button.pressed.connect(_toggle_role_family)
	family_row.add_child(role_family_toggle_button)
	var behavior_row := BoxContainer.new()
	behavior_row.set_meta("mobile_wrap_actions", true)
	behavior_row.add_theme_constant_override("separation", 14)
	column.add_child(behavior_row)
	role_behavior_button = _button(_t("army.role.attack_ends_activation"), 480, 58)
	role_behavior_button.tooltip_text = _t("army.role.behavior_tooltip")
	role_behavior_button.pressed.connect(_toggle_role_behavior)
	behavior_row.add_child(role_behavior_button)
	role_growth_button = _button(_t("army.growth.open"), 420, 58)
	role_growth_button.tooltip_text = _t("army.growth.open_tooltip")
	role_growth_button.pressed.connect(_open_growth)
	behavior_row.add_child(role_growth_button)
	role_inventory_button = _button(_t("inventory.open"), 0, 58)
	role_inventory_button.pressed.connect(_open_role_inventory)
	column.add_child(role_inventory_button)
	role_matchups_button = _button(_t("army.matchups.open"), 0, 56)
	role_matchups_button.pressed.connect(func(): role_matchups_editor.open(project, role_unit_type_id, role_matchups_button))
	column.add_child(role_matchups_button)
	starting_stats_button = _button(_t("army.starts.open"), 0, 56)
	starting_stats_button.pressed.connect(func(): starting_stats_editor.open(starting_stats_button))
	column.add_child(starting_stats_button)
	role_detach_button = _button(_t("army.role.detach"), 480, 58)
	role_detach_button.tooltip_text = _t("army.role.detach_tooltip")
	role_detach_button.pressed.connect(_detach_role_baseline)
	behavior_row.add_child(role_detach_button)
	var dependency_row := BoxContainer.new()
	dependency_row.set_meta("mobile_wrap_actions", true)
	dependency_row.add_theme_constant_override("separation", 14)
	column.add_child(dependency_row)
	role_dependency_button = _button(_t("army.delete.role_open"), 500, 54)
	role_dependency_button.tooltip_text = _t("army.delete.role_tooltip")
	role_dependency_button.pressed.connect(_open_role_dependency_review)
	dependency_row.add_child(role_dependency_button)
	faction_dependency_button = _button(_t("army.delete.side_open"), 500, 54)
	faction_dependency_button.tooltip_text = _t("army.delete.side_tooltip")
	faction_dependency_button.pressed.connect(_open_faction_dependency_review)
	dependency_row.add_child(faction_dependency_button)
	var dependency_note := _label(
		_t("army.delete.role_note"),
		15,
		Color("718896")
	)
	dependency_note.custom_minimum_size = Vector2(420, 54)
	dependency_note.vertical_alignment = VERTICAL_ALIGNMENT_CENTER
	dependency_row.add_child(dependency_note)
	column.add_child(_label(_t("army.role.stats"), 16, Color("e6b86d")))
	var grid := GridContainer.new()
	grid.columns = 2
	grid.set_meta("mobile_fit_columns", true)
	grid.add_theme_constant_override("h_separation", 20)
	grid.add_theme_constant_override("v_separation", 7)
	column.add_child(grid)
	for definition: Dictionary in ROLE_STATS:
		var key := str(definition.key)
		var row := BoxContainer.new()
		row.set_meta("mobile_wrap_actions", true)
		row.custom_minimum_size = Vector2(720, 44)
		row.add_theme_constant_override("separation", 8)
		grid.add_child(row)
		var label := _label(_stat_label(key), 15, Color("a9bdc9"))
		label.custom_minimum_size = Vector2(190, 44)
		label.vertical_alignment = VERTICAL_ALIGNMENT_CENTER
		row.add_child(label)
		var controls := HBoxContainer.new()
		controls.add_theme_constant_override("separation", 8)
		row.add_child(controls)
		var minus := _button("−", 88, 42)
		minus.pressed.connect(_adjust_role_stat.bind(key, -1))
		controls.add_child(minus)
		var value := _label("0", 20, Color("f2f7f9"))
		value.custom_minimum_size = Vector2(210, 42)
		value.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
		value.vertical_alignment = VERTICAL_ALIGNMENT_CENTER
		controls.add_child(value)
		var plus := _button("+", 88, 42)
		plus.pressed.connect(_adjust_role_stat.bind(key, 1))
		controls.add_child(plus)
		role_stat_labels[key] = value
		role_stat_buttons.append(minus)
		role_stat_buttons.append(plus)
	var footer := BoxContainer.new()
	footer.set_meta("mobile_wrap_actions", true)
	footer.add_theme_constant_override("separation", 14)
	column.add_child(footer)
	var done := _button(_t("army.done"), 280, 60)
	done.pressed.connect(_close_role)
	footer.add_child(done)
	var guidance := _label(
		_t("army.role.footer"),
		16, Color("718896")
	)
	guidance.custom_minimum_size = Vector2(1120, 60)
	guidance.vertical_alignment = VERTICAL_ALIGNMENT_CENTER
	footer.add_child(guidance)


func _build_dependency_layer() -> void:
	dependency_layer = Control.new()
	dependency_layer.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	dependency_layer.mouse_filter = Control.MOUSE_FILTER_STOP
	dependency_layer.visible = false
	dependency_layer.z_index = 70
	add_child(dependency_layer)
	var shade := ColorRect.new()
	shade.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	shade.color = Color(0.003, 0.008, 0.014, 0.96)
	shade.mouse_filter = Control.MOUSE_FILTER_STOP
	dependency_layer.add_child(shade)
	var panel := PanelContainer.new()
	panel.position = Vector2(330, 105)
	panel.size = Vector2(1260, 870)
	panel.add_theme_stylebox_override(
		"panel", _panel(Color("0a1823"), 24, Color(0.72, 0.48, 0.24, 0.72))
	)
	dependency_layer.add_child(panel)
	var column := VBoxContainer.new()
	column.add_theme_constant_override("separation", 15)
	panel.add_child(column)
	column.add_child(_label(_t("army.delete.safe"), 18, Color("e6b86d")))
	dependency_heading = _label(_t("army.delete.heading"), 29, Color("f2f7f9"))
	dependency_heading.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	dependency_heading.custom_minimum_size.y = 66
	column.add_child(dependency_heading)
	dependency_kind_select = OptionButton.new()
	dependency_kind_select.custom_minimum_size = Vector2(1120, 60)
	dependency_kind_select.add_theme_font_size_override("font_size", 19)
	dependency_kind_select.item_selected.connect(_select_dependency_choice)
	column.add_child(dependency_kind_select)
	dependency_summary = _label("", 19, Color("a9bdc9"))
	dependency_summary.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	dependency_summary.custom_minimum_size.y = 78
	column.add_child(dependency_summary)
	var uses_panel := PanelContainer.new()
	uses_panel.size_flags_vertical = Control.SIZE_EXPAND_FILL
	uses_panel.add_theme_stylebox_override(
		"panel", _panel(Color("0c1d29"), 14, Color(0.35, 0.45, 0.72, 0.42))
	)
	column.add_child(uses_panel)
	dependency_uses = RichTextLabel.new()
	dependency_uses.custom_minimum_size = Vector2(1120, 350)
	dependency_uses.add_theme_font_size_override("normal_font_size", 18)
	dependency_uses.add_theme_color_override("default_color", Color("dce8ed"))
	uses_panel.add_child(dependency_uses)
	var note := _label(
		_t("army.delete.help"),
		16,
		Color("718896")
	)
	note.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	note.custom_minimum_size.y = 44
	column.add_child(note)
	var actions := BoxContainer.new()
	actions.set_meta("mobile_wrap_actions", true)
	actions.add_theme_constant_override("separation", 14)
	column.add_child(actions)
	dependency_delete_button = _button(_t("army.delete.cannot"), 380, 64)
	dependency_delete_button.pressed.connect(_confirm_dependency_delete)
	actions.add_child(dependency_delete_button)
	dependency_close_button = _button(_t("army.delete.keep"), 260, 64)
	dependency_close_button.pressed.connect(_close_dependency_review)
	actions.add_child(dependency_close_button)


func _build_side_layer() -> void:
	side_layer = Control.new()
	side_layer.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	side_layer.visible = false
	side_layer.z_index = 55
	add_child(side_layer)
	var shade := ColorRect.new()
	shade.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	shade.color = Color(0.003, 0.008, 0.014, 0.95)
	shade.mouse_filter = Control.MOUSE_FILTER_STOP
	side_layer.add_child(shade)
	var panel := PanelContainer.new()
	panel.position = Vector2(430, 205)
	panel.size = Vector2(1060, 670)
	panel.add_theme_stylebox_override(
		"panel", _panel(Color("0a1823"), 24, Color(0.72, 0.48, 0.24, 0.72))
	)
	side_layer.add_child(panel)
	var column := VBoxContainer.new()
	column.add_theme_constant_override("separation", 18)
	panel.add_child(column)
	column.add_child(_label(_t("army.side.new"), 18, Color("e6b86d")))
	column.add_child(_label(_t("army.side.title"), 30, Color("f2f7f9")))
	var note := _label(
		_t("army.side.help"),
		17, Color("a9bdc9")
	)
	note.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	note.custom_minimum_size.y = 56
	column.add_child(note)
	column.add_child(_label(_t("army.side.name"), 15, Color("69d9ff")))
	side_name = LineEdit.new()
	side_name.max_length = 160
	side_name.custom_minimum_size = Vector2(960, 64)
	side_name.add_theme_font_size_override("font_size", 22)
	column.add_child(side_name)
	column.add_child(_label(_t("army.side.colour"), 15, Color("69d9ff")))
	side_colour = OptionButton.new()
	side_colour.custom_minimum_size = Vector2(960, 64)
	side_colour.add_theme_font_size_override("font_size", 20)
	for choice: Dictionary in [
		{"id": "", "label": _t("army.colour.automatic")},
		{"id": "blue", "label": _t("army.colour.blue")},
		{"id": "red", "label": _t("army.colour.red")},
		{"id": "green", "label": _t("army.colour.green")},
		{"id": "violet", "label": _t("army.colour.violet")},
		{"id": "amber", "label": _t("army.colour.amber")},
		{"id": "bone", "label": _t("army.colour.bone")},
	]:
		side_colour.add_item(str(choice.label))
		side_colour.set_item_metadata(side_colour.item_count - 1, choice.id)
	column.add_child(side_colour)
	var actions := BoxContainer.new()
	actions.set_meta("mobile_wrap_actions", true)
	actions.add_theme_constant_override("separation", 14)
	column.add_child(actions)
	var create := _button(_t("army.side.create_use"), 320, 64)
	create.pressed.connect(_create_side)
	actions.add_child(create)
	var cancel := _button(_t("army.cancel"), 260, 64)
	cancel.pressed.connect(_close_new_side)
	actions.add_child(cancel)


func _build_growth_layer() -> void:
	growth_layer = Control.new()
	growth_layer.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	growth_layer.visible = false
	growth_layer.z_index = 55
	add_child(growth_layer)
	var shade := ColorRect.new()
	shade.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	shade.color = Color(0.003, 0.008, 0.014, 0.96)
	shade.mouse_filter = Control.MOUSE_FILTER_STOP
	growth_layer.add_child(shade)
	var panel := PanelContainer.new()
	panel.position = Vector2(170, 55)
	panel.size = Vector2(1580, 930)
	panel.add_theme_stylebox_override(
		"panel", _panel(Color("0a1823"), 24, Color(0.72, 0.48, 0.24, 0.72))
	)
	growth_layer.add_child(panel)
	var column := VBoxContainer.new()
	column.add_theme_constant_override("separation", 9)
	panel.add_child(column)
	column.add_child(_label(_t("army.growth.heading"), 17, Color("e6b86d")))
	growth_title_label = _label(_t("army.growth.default_title"), 29, Color("f2f7f9"))
	column.add_child(growth_title_label)
	var note := _label(
		_t("army.growth.help"),
		16, Color("a9bdc9")
	)
	note.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	note.custom_minimum_size.y = 32
	column.add_child(note)

	var appearance_row := BoxContainer.new()
	appearance_row.set_meta("mobile_wrap_actions", true)
	appearance_row.add_theme_constant_override("separation", 14)
	column.add_child(appearance_row)
	var style_label := _label(_t("army.growth.look"), 15, Color("69d9ff"))
	style_label.custom_minimum_size = Vector2(160, 54)
	style_label.vertical_alignment = VERTICAL_ALIGNMENT_CENTER
	appearance_row.add_child(style_label)
	growth_style = OptionButton.new()
	growth_style.custom_minimum_size = Vector2(520, 54)
	growth_style.add_theme_font_size_override("font_size", 18)
	growth_style.add_item(_t("army.growth.follow_style"))
	growth_style.set_item_metadata(0, "")
	for style_name: String in ArtLibrary.STYLE_NAMES:
		growth_style.add_item(_t("army.style." + style_name))
		growth_style.set_item_metadata(growth_style.item_count - 1, style_name)
	growth_style.item_selected.connect(_change_growth_choice.bind("characterStyleId"))
	appearance_row.add_child(growth_style)
	var figure_label := _label(_t("army.growth.figure"), 15, Color("69d9ff"))
	figure_label.custom_minimum_size = Vector2(150, 54)
	figure_label.vertical_alignment = VERTICAL_ALIGNMENT_CENTER
	appearance_row.add_child(figure_label)
	growth_figure = OptionButton.new()
	growth_figure.custom_minimum_size = Vector2(560, 54)
	growth_figure.add_theme_font_size_override("font_size", 18)
	for choice: Dictionary in [
		{"id": "", "label": _t("army.growth.follow_figure")},
		{"id": "first", "label": _t("army.figure.first")},
		{"id": "second", "label": _t("army.figure.second")},
	]:
		growth_figure.add_item(str(choice.label))
		growth_figure.set_item_metadata(growth_figure.item_count - 1, choice.id)
	growth_figure.item_selected.connect(_change_growth_choice.bind("characterFigureId"))
	appearance_row.add_child(growth_figure)

	var silhouette_row := BoxContainer.new()
	silhouette_row.set_meta("mobile_wrap_actions", true)
	silhouette_row.add_theme_constant_override("separation", 14)
	column.add_child(silhouette_row)
	var arch_label := _label("SILHOUETTE", 15, Color("69d9ff"))
	arch_label.custom_minimum_size = Vector2(160, 54)
	arch_label.vertical_alignment = VERTICAL_ALIGNMENT_CENTER
	silhouette_row.add_child(arch_label)
	growth_archetype = OptionButton.new()
	growth_archetype.custom_minimum_size = Vector2(400, 54)
	growth_archetype.add_theme_font_size_override("font_size", 18)
	growth_archetype.add_item("Automatic (from role name)")
	growth_archetype.set_item_metadata(0, "")
	for arch_name: String in ArtLibrary.ARCHETYPE_NAMES:
		growth_archetype.add_item(arch_name.capitalize())
		growth_archetype.set_item_metadata(growth_archetype.item_count - 1, arch_name)
	growth_archetype.item_selected.connect(_change_growth_choice.bind("characterArchetypeId"))
	silhouette_row.add_child(growth_archetype)
	growth_preview = TextureRect.new()
	growth_preview.custom_minimum_size = Vector2(64, 64)
	growth_preview.expand_mode = TextureRect.EXPAND_IGNORE_SIZE
	growth_preview.stretch_mode = TextureRect.STRETCH_KEEP_ASPECT_CENTERED
	growth_preview.texture_filter = CanvasItem.TEXTURE_FILTER_NEAREST
	silhouette_row.add_child(growth_preview)

	column.add_child(_label(_t("army.growth.rewards"), 15, Color("e6b86d")))
	var reward_row := BoxContainer.new()
	reward_row.set_meta("mobile_wrap_actions", true)
	reward_row.add_theme_constant_override("separation", 12)
	column.add_child(reward_row)
	_build_growth_stepper(reward_row, _t("army.growth.xp_defeated"), "experienceAward", 365, false)
	_build_growth_stepper(reward_row, _t("army.growth.xp_level"), "experiencePerLevel", 365, false)
	_build_growth_stepper(reward_row, _t("army.growth.xp_healing"), "healingExperience", 365, false)
	var drop_row := BoxContainer.new()
	drop_row.set_meta("mobile_wrap_actions", true)
	drop_row.add_theme_constant_override("separation", 12)
	column.add_child(drop_row)
	var drop_label := _label(_t("army.growth.item_drop"), 14, Color("69d9ff"))
	drop_label.custom_minimum_size = Vector2(145, 52)
	drop_label.vertical_alignment = VERTICAL_ALIGNMENT_CENTER
	drop_row.add_child(drop_label)
	growth_drop = OptionButton.new()
	growth_drop.custom_minimum_size = Vector2(400, 52)
	growth_drop.add_theme_font_size_override("font_size", 17)
	growth_drop.item_selected.connect(_change_growth_drop)
	drop_row.add_child(growth_drop)
	_build_growth_stepper(drop_row, _t("army.growth.drop_chance"), "dropChance", 570, true)

	column.add_child(_label(_t("army.growth.level_chance"), 15, Color("e6b86d")))
	var growth_grid := GridContainer.new()
	growth_grid.columns = 2
	growth_grid.set_meta("mobile_fit_columns", true)
	growth_grid.add_theme_constant_override("h_separation", 22)
	growth_grid.add_theme_constant_override("v_separation", 5)
	column.add_child(growth_grid)
	for definition: Dictionary in GROWTH_STATS:
		_build_growth_stepper(
			growth_grid, _stat_label(str(definition.key)), str(definition.key), 716, false
		)

	var footer := BoxContainer.new()
	footer.set_meta("mobile_wrap_actions", true)
	footer.add_theme_constant_override("separation", 16)
	column.add_child(footer)
	growth_starting_stats_button = _button(_t("army.starts.open"), 300, 58)
	growth_starting_stats_button.pressed.connect(func(): starting_stats_editor.open(growth_starting_stats_button))
	footer.add_child(growth_starting_stats_button)
	var done := _button(_t("army.done"), 280, 58)
	done.pressed.connect(_close_growth)
	footer.add_child(done)
	var guidance := _label(
		_t("army.growth.footer"),
		15, Color("718896")
	)
	guidance.custom_minimum_size = Vector2(1120, 58)
	guidance.vertical_alignment = VERTICAL_ALIGNMENT_CENTER
	footer.add_child(guidance)


func _build_growth_stepper(
	parent: Container, label_text: String, key: String, width: int, drop_control: bool
) -> void:
	var row := BoxContainer.new()
	row.set_meta("mobile_wrap_actions", true)
	row.custom_minimum_size = Vector2(width, 46)
	row.add_theme_constant_override("separation", 7)
	parent.add_child(row)
	var label := _label(label_text, 14, Color("a9bdc9"))
	label.custom_minimum_size = Vector2(190 if width > 600 else 155, 46)
	label.vertical_alignment = VERTICAL_ALIGNMENT_CENTER
	row.add_child(label)
	var controls := HBoxContainer.new()
	controls.add_theme_constant_override("separation", 8)
	row.add_child(controls)
	var value := SpinBox.new()
	value.min_value = 1 if key in ["experiencePerLevel", "dropChance"] else 0
	value.max_value = 100 if drop_control or key not in ["experienceAward", "experiencePerLevel", "healingExperience"] else 65535
	value.step = 1
	value.custom_minimum_size = Vector2(165 if width > 600 else 105, 44)
	value.alignment = HORIZONTAL_ALIGNMENT_CENTER
	value.get_line_edit().virtual_keyboard_type = LineEdit.KEYBOARD_TYPE_NUMBER
	value.value_changed.connect(_set_role_detail.bind(key))
	var minus := _button("−", 72, 44)
	minus.pressed.connect(func(): value.value -= 1)
	controls.add_child(minus)
	controls.add_child(value)
	var plus := _button("+", 72, 44)
	plus.pressed.connect(func(): value.value += 1)
	controls.add_child(plus)
	growth_values[key] = value
	if drop_control:
		growth_drop_buttons.append(minus)
		growth_drop_buttons.append(plus)


func _build_loadout_layer() -> void:
	loadout_layer = Control.new()
	loadout_layer.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	loadout_layer.visible = false
	loadout_layer.z_index = 50
	add_child(loadout_layer)
	var shade := ColorRect.new()
	shade.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	shade.color = Color(0.003, 0.008, 0.014, 0.92)
	shade.mouse_filter = Control.MOUSE_FILTER_STOP
	loadout_layer.add_child(shade)
	var panel := PanelContainer.new()
	panel.position = Vector2(360, 115)
	panel.size = Vector2(1200, 850)
	panel.add_theme_stylebox_override(
		"panel", _panel(Color("0a1823"), 24, Color(0.72, 0.48, 0.24, 0.72))
	)
	loadout_layer.add_child(panel)
	var column := VBoxContainer.new()
	column.add_theme_constant_override("separation", 13)
	panel.add_child(column)
	column.add_child(_label(_t("army.loadout.heading"), 18, Color("e6b86d")))
	column.add_child(_label(_t("army.loadout.title"), 32, Color("f2f7f9")))
	loadout_role_label = _label(_t("army.loadout.default_role"), 18, Color("69d9ff"))
	column.add_child(loadout_role_label)
	var explanation := _label(
		_t("army.loadout.help"),
		17, Color("a9bdc9")
	)
	explanation.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	explanation.custom_minimum_size.y = 52
	column.add_child(explanation)
	loadout_summary_label = _label(_t("army.loadout.empty_summary"), 16, Color("f2f7f9"))
	loadout_summary_label.custom_minimum_size.y = 82
	column.add_child(loadout_summary_label)
	column.add_child(_label(_t("army.loadout.category"), 15, Color("69d9ff")))
	loadout_kind = OptionButton.new()
	loadout_kind.custom_minimum_size = Vector2(1100, 60)
	loadout_kind.add_theme_font_size_override("font_size", 20)
	loadout_kind.item_selected.connect(_refresh_loadout_assets)
	column.add_child(loadout_kind)
	column.add_child(_label(_t("army.loadout.choice"), 15, Color("69d9ff")))
	loadout_asset = OptionButton.new()
	loadout_asset.custom_minimum_size = Vector2(1100, 60)
	loadout_asset.add_theme_font_size_override("font_size", 20)
	loadout_asset.item_selected.connect(_refresh_loadout_value)
	column.add_child(loadout_asset)
	loadout_value_label = _label(_t("army.loadout.not_included"), 21, Color("a9bdc9"))
	loadout_value_label.custom_minimum_size = Vector2(1100, 48)
	loadout_value_label.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	column.add_child(loadout_value_label)
	var actions := BoxContainer.new()
	actions.set_meta("mobile_wrap_actions", true)
	actions.add_theme_constant_override("separation", 14)
	column.add_child(actions)
	loadout_toggle_button = _button(_t("army.loadout.add"), 360, 64)
	loadout_toggle_button.pressed.connect(_toggle_loadout)
	actions.add_child(loadout_toggle_button)
	var done := _button(_t("army.done"), 260, 64)
	done.pressed.connect(_close_loadout)
	actions.add_child(done)


func _set_status(message: String, failure: bool) -> void:
	status_label.text = message
	status_label.add_theme_color_override(
		"font_color", Color("ff7a83") if failure else Color("72e08f")
	)
	# A form must explain a refused edit inside the form, above its actions.
	# The main editor's status is covered by the modal's background.
	var feedback: Label = null
	if guide_layer != null and guide_layer.visible:
		feedback = guide_feedback_label
	elif rules_layer != null and rules_layer.visible:
		feedback = rules_feedback_label
	if feedback != null:
		_set_form_feedback(feedback, message, failure)
		if failure:
			_reveal_form_feedback(feedback)
	elif failure and not message.strip_edges().is_empty():
		CreatorShell.show_toast(self, message, true)


func _clear_all_shared_supplies() -> void:
	var campaign := _current_campaign()
	if campaign.is_empty():
		return
	var candidate := project.duplicate(true)
	var list: Array = candidate.get("campaigns", [])
	for index in list.size():
		if not list[index] is Dictionary or str(list[index].get("id", "")) != str(campaign.get("id", "")):
			continue
		var updated: Dictionary = list[index].duplicate(true)
		updated.erase("startingStore")
		var flow: Variant = updated.get("flow", {})
		if flow is Dictionary:
			var flow_copy: Dictionary = flow.duplicate(true)
			var nodes: Array = flow_copy.get("nodes", []).duplicate(true)
			for n_idx in nodes.size():
				if nodes[n_idx] is Dictionary:
					var n_copy: Dictionary = nodes[n_idx].duplicate(true)
					n_copy.erase("grants")
					nodes[n_idx] = n_copy
			flow_copy["nodes"] = nodes
			updated["flow"] = flow_copy
		list[index] = updated
		break
	candidate["campaigns"] = list
	if _accept_role_project(candidate, "CLEARED ALL SHARED SUPPLIES"):
		_refresh_supply_value()


func _unit_portrait_texture(unit_type: Dictionary) -> Texture2D:
	if art == null or unit_type.is_empty():
		return null
	var role_class := {}
	for cls: Variant in project.get("classes", []):
		if cls is Dictionary and str(cls.get("id", "")) == str(unit_type.get("classId", "")):
			role_class = cls
			break
	var style := str(unit_type.get("characterStyleId", project.get("characterStyleId", "medieval")))
	var figure := str(unit_type.get("characterFigureId", project.get("characterFigureId", "first")))
	var archetype := str(unit_type.get("characterArchetypeId", ""))
	if archetype.is_empty():
		archetype = str(role_class.get("name", unit_type.get("name", "knight"))).to_lower()
	var colour := "blue"
	for faction: Variant in project.get("factions", []):
		if faction is Dictionary and str(faction.get("id", "")) == str(unit_type.get("factionId", "")):
			colour = str(faction.get("color", "blue"))
			break
	if art.has_method("unit_frame"):
		return art.unit_frame(archetype, colour, "idle", 0, style, figure)
	return null


func _stat_label(key: String) -> String:
	return _t(str({
		"health": "army.stat.health", "strength": "army.stat.strength",
		"defense": "army.stat.defense", "resistance": "army.stat.resistance",
		"movement": "army.stat.movement", "actionPoints": "army.stat.actions",
		"skill": "army.stat.skill", "luck": "army.stat.luck",
		"evasion": "army.stat.evasion", "magic": "army.stat.magic",
		"speed": "army.stat.speed", "rangeBonus": "army.stat.weapon_range",
	}.get(key, "army.stat.unknown")))


func _field_label(field: String) -> String:
	var normalized := field.replace("_", "").to_lower()
	var message_id := str({
		"name": "army.field.name", "role": "army.field.role",
		"classid": "army.field.role", "basestats": "army.field.base_stats",
		"factionid": "army.field.side", "startingweaponids": "army.field.weapons",
		"startingitemids": "army.field.items", "abilityids": "army.field.abilities",
	}.get(normalized, ""))
	return _t(message_id) if not message_id.is_empty() else field.replace("_", " ").to_upper()


func _t(message_id: String, values: Dictionary = {}) -> String:
	return Localization.text(message_id, values)


func _label(value: String, size: int, colour: Color) -> Label:
	var label := Label.new()
	label.text = value
	label.add_theme_font_size_override("font_size", size)
	label.add_theme_color_override("font_color", colour)
	return label


func _button(value: String, width: int, height: int) -> Button:
	var button := Button.new()
	button.text = value
	button.custom_minimum_size = Vector2(width, height)
	button.add_theme_font_size_override("font_size", 18)
	button.add_theme_color_override("font_color", Color("dcebf0"))
	button.add_theme_color_override("font_hover_color", Color("071018"))
	button.add_theme_color_override("font_pressed_color", Color("071018"))
	button.add_theme_color_override("font_focus_color", Color("071018"))
	button.add_theme_stylebox_override(
		"normal", _panel(Color("102633"), 10, Color(0.35, 0.45, 0.72, 0.36))
	)
	var active := _panel(Color("e6b86d"), 10, Color("ffe0a6"))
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
	style.content_margin_left = 20
	style.content_margin_right = 20
	style.content_margin_top = 18
	style.content_margin_bottom = 18
	return style


func _fit_mobile_canvas() -> void:
	load("res://scripts/mobile_layout.gd").fit_canvas(self)
	if OS.has_feature("android"):
		load("res://scripts/creator/mobile_creator_layout.gd").install.call_deferred(self)


func _notification(what: int) -> void:
	if what == NOTIFICATION_APPLICATION_PAUSED and OS.has_feature("android") and (dirty or form_dirty) and library != null:
		if form_dirty:
			_commit_visible_member(false)
		library.save_editor_draft(project_id, source)
	if what == NOTIFICATION_WM_GO_BACK_REQUEST:
		var cancel := InputEventAction.new()
		cancel.action = "ui_cancel"
		cancel.pressed = true
		_unhandled_input(cancel)


func _role_weapon_affinities(unit_type: Dictionary) -> Array:
	for value: Variant in project.get("classes", []):
		if value is Dictionary and str(value.get("id", "")) == str(unit_type.get("classId", "")):
			if value.has("allowedWeaponTypeIds"):
				return value.get("allowedWeaponTypeIds", []).duplicate()
	var all: Array = []
	for value: Variant in project.get("weaponTypes", []):
		if value is Dictionary:
			all.append(str(value.get("id", "")))
	return all


func _multi_choice_button() -> MenuButton:
	var button := MenuButton.new()
	button.custom_minimum_size = Vector2(670, 54)
	button.add_theme_font_size_override("font_size", 18)
	button.get_popup().hide_on_checkable_item_selection = false
	button.get_popup().add_theme_font_size_override("font_size", 20)
	button.get_popup().about_to_popup.connect(func():
		var font := button.get_theme_font_size("font_size")
		button.get_popup().add_theme_font_size_override("font_size", font)
		button.get_popup().add_theme_constant_override("v_separation", maxi(20, font * 2))
	)
	return button


func _fill_multi_choice(button: MenuButton, values: Array, selected: Array, title: String, changed: Callable = Callable()) -> void:
	var popup := button.get_popup()
	for connection: Dictionary in popup.id_pressed.get_connections():
		popup.id_pressed.disconnect(connection.callable)
	popup.clear()
	var names: Array[String] = []
	for value: Variant in values:
		if not value is Dictionary:
			continue
		var identity := str(value.get("id", ""))
		var label := str(value.get("name", identity))
		popup.add_check_item(label)
		var index := popup.item_count - 1
		popup.set_item_metadata(index, identity)
		popup.set_item_checked(index, selected.has(identity))
	for identity: Variant in selected:
		for value: Variant in values:
			if value is Dictionary and str(value.get("id", "")) == str(identity):
				names.append(str(value.get("name", identity)))
				break
	button.text = title + ": " + (", ".join(names) if not names.is_empty() else _t("army.personal.none"))
	popup.id_pressed.connect(func(index: int) -> void:
		var identity := str(popup.get_item_metadata(index))
		if selected.has(identity):
			selected.erase(identity)
		else:
			selected.append(identity)
		_fill_multi_choice(button, values, selected, title, changed)
		if changed.is_valid():
			changed.call()
	)


func _defeat_choice() -> OptionButton:
	var option := _guide_option()
	for policy: String in ["inherit", "permanent", "withdraw", "loseBattle"]:
		option.add_item(_t("army.personal.defeat." + policy))
		option.set_item_metadata(option.item_count - 1, policy)
	return option


func _ensure_guide_weapon_affinity(_index: int = 0) -> void:
	guide_affinities.visible = not project.get("weaponTypes", []).is_empty()
	var weapon := _weapon_by_id(_selected_metadata(guide_weapon))
	var family := str(weapon.get("weaponTypeId", ""))
	if not family.is_empty() and not guide_affinity_ids.has(family):
		guide_affinity_ids.append(family)
	_fill_multi_choice(guide_affinities, project.get("weaponTypes", []), guide_affinity_ids, _t("army.personal.affinities"), _refresh_guide_feedback)
	_refresh_guide_feedback()


func _starting_weapon_summary(identities: Array) -> String:
	if identities.is_empty():
		return _t("army.personal.starts_unarmed")
	var first := _weapon_by_id(str(identities[0]))
	var summary := _t("army.personal.starts_equipped", {
		"weapon": str(first.get("name", identities[0])),
	})
	if identities.size() > 1:
		var others: Array[String] = []
		for identity: Variant in identities.slice(1):
			others.append(str(_weapon_by_id(str(identity)).get("name", identity)))
		summary += "\n" + _t("army.personal.also_carries", {"weapons": ", ".join(others)})
	return summary


func _weapon_affinity_problem(affinities: Array, weapons: Array) -> String:
	for identity: Variant in weapons:
		var weapon := _weapon_by_id(str(identity))
		var family_id := str(weapon.get("weaponTypeId", ""))
		# Untyped legacy weapons retain their existing unrestricted behavior.
		if family_id.is_empty() or affinities.has(family_id):
			continue
		var family_name := family_id
		for family: Variant in project.get("weaponTypes", []):
			if family is Dictionary and str(family.get("id", "")) == family_id:
				family_name = str(family.get("name", family_id))
				break
		return _t("army.personal.weapon_needs_affinity", {
			"weapon": str(weapon.get("name", identity)), "family": family_name,
		})
	return ""


func _refresh_guide_feedback(_value: Variant = null) -> void:
	if guide_create_button == null or guide_feedback_label == null:
		return
	var weapon := _selected_metadata(guide_weapon)
	var kit: Array = [] if weapon.is_empty() else [weapon]
	guide_kit_label.text = _starting_weapon_summary(kit)
	var problem := _weapon_affinity_problem(guide_affinity_ids, kit)
	if guide_name.text.strip_edges().is_empty() or guide_role_name.text.strip_edges().is_empty():
		problem = _t("army.guide.names_needed")
	elif guide_template.selected < 0 or guide_join.selected < 0:
		problem = _t("army.error.guided_required")
	guide_create_button.disabled = not problem.is_empty()
	_set_form_feedback(guide_feedback_label, problem, true)


func _refresh_personal_rules_feedback() -> void:
	if rules_apply_button == null:
		return
	var role := _unit_type(str(_current_member().get("unitTypeId", "")))
	var kit: Array = rules_weapon_ids if rules_personal_kit.button_pressed else role.get("startingWeaponIds", [])
	var affinities: Array = rules_affinity_ids if rules_personal_affinities.button_pressed else _role_weapon_affinities(role)
	var summary := _starting_weapon_summary(kit)
	rules_kit_label.text = summary if rules_personal_kit.button_pressed else _t("army.personal.role_kit_summary", {"summary": summary})
	var problem := _weapon_affinity_problem(affinities, kit)
	var carried := str(_current_campaign().get("inventoryMode", "")) == "carried"
	rules_enable_inventory.visible = not carried
	rules_inventory_help.visible = not carried
	rules_personal_capacity.disabled = not carried
	rules_capacity.editable = carried and rules_personal_capacity.button_pressed
	for button: Button in rules_capacity_buttons: button.disabled = not rules_capacity.editable
	var pack_limit: int = int(rules_capacity.value) if rules_personal_capacity.button_pressed else int(role.get("carryCapacity", -1))
	var copies: int = kit.size() + role.get("startingItemIds", []).size()
	rules_capacity_summary.text = _t("inventory.pack_summary", {"used": copies, "capacity": pack_limit}) if pack_limit >= 0 else _t("inventory.unlimited_pack", {"used": copies})
	if carried and pack_limit >= 0 and copies > pack_limit and problem.is_empty():
		problem = _t("inventory.pack_overflow", {"used": copies, "capacity": pack_limit})
	rules_apply_button.disabled = not problem.is_empty()
	_set_form_feedback(rules_feedback_label, problem, true)


func _set_form_feedback(label: Label, message: String, failure: bool) -> void:
	label.text = message
	label.visible = not message.is_empty()
	label.add_theme_color_override("font_color", Color("ff7a83") if failure else Color("72e08f"))


func _reveal_form_feedback(label: Label) -> void:
	# A newly shown/wrapped message changes the form height after container
	# sorting. Reveal its final bounds, including on a dense mobile display.
	await get_tree().process_frame
	await get_tree().process_frame
	if not is_instance_valid(label) or not label.is_visible_in_tree():
		return
	var parent := label.get_parent()
	while parent != null:
		if parent is ScrollContainer:
			parent.call_deferred("ensure_control_visible", label)
		parent = parent.get_parent()


func _build_personal_rules_layer() -> void:
	rules_layer = Control.new()
	rules_layer.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	rules_layer.visible = false
	rules_layer.z_index = 75
	add_child(rules_layer)
	var shade := ColorRect.new()
	shade.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	shade.color = Color(0.003, 0.008, 0.014, 0.97)
	rules_layer.add_child(shade)
	var panel := PanelContainer.new()
	panel.position = Vector2(310, 90)
	panel.size = Vector2(1300, 900)
	panel.add_theme_stylebox_override("panel", _panel(Color("0a1823"), 24, Color("72e08f")))
	rules_layer.add_child(panel)
	var scroll := ScrollContainer.new()
	scroll.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	panel.add_child(scroll)
	var column := VBoxContainer.new()
	column.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	column.add_theme_constant_override("separation", 16)
	scroll.add_child(column)
	column.add_child(_label(_t("inventory.hero_heading"), 28, Color("72e08f")))
	var help := _label(_t("army.personal.help"), 18, Color("a9bdc9"))
	help.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	column.add_child(help)
	column.add_child(_label(_t("army.starts.hero_level"), 18, Color("e6b86d")))
	rules_starting_level = SpinBox.new()
	rules_starting_level.min_value = 1
	rules_starting_level.max_value = 99
	rules_starting_level.custom_minimum_size.y = 54
	rules_starting_level.tooltip_text = _t("army.starts.hero_level_help")
	rules_starting_level.get_line_edit().add_theme_font_size_override("font_size", 20)
	column.add_child(rules_starting_level)
	rules_fixed_stats = CheckButton.new()
	rules_fixed_stats.text = _t("army.starts.hero_fixed")
	rules_fixed_stats.tooltip_text = _t("army.starts.hero_fixed_help")
	rules_fixed_stats.custom_minimum_size.y = 54
	column.add_child(rules_fixed_stats)
	rules_personal_affinities = CheckButton.new()
	rules_personal_affinities.text = _t("army.personal.override_affinities")
	rules_personal_affinities.custom_minimum_size.y = 54
	column.add_child(rules_personal_affinities)
	rules_affinities = _multi_choice_button()
	column.add_child(rules_affinities)
	rules_personal_affinities.toggled.connect(func(enabled: bool):
		rules_affinities.disabled = not enabled
		_refresh_personal_rules_feedback()
	)
	rules_personal_kit = CheckButton.new()
	rules_personal_kit.text = _t("army.personal.override_kit")
	rules_personal_kit.custom_minimum_size.y = 54
	column.add_child(rules_personal_kit)
	rules_weapons = _multi_choice_button()
	column.add_child(rules_weapons)
	rules_personal_kit.toggled.connect(func(enabled: bool):
		rules_weapons.disabled = not enabled
		_refresh_personal_rules_feedback()
	)
	rules_kit_label = _label("", 18, Color("72e08f"))
	rules_kit_label.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	column.add_child(rules_kit_label)
	rules_inventory_help = _label(_t("inventory.mode_help"), 18, Color("a9bdc9"))
	rules_inventory_help.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	column.add_child(rules_inventory_help)
	rules_enable_inventory = _button(_t("inventory.enable"), 0, 56)
	rules_enable_inventory.pressed.connect(_enable_member_inventory)
	column.add_child(rules_enable_inventory)
	rules_personal_capacity = CheckButton.new()
	rules_personal_capacity.text = _t("inventory.personal_capacity")
	rules_personal_capacity.custom_minimum_size.y = 54
	rules_personal_capacity.toggled.connect(func(_value: bool): _refresh_personal_rules_feedback())
	column.add_child(rules_personal_capacity)
	var capacity_row := HBoxContainer.new()
	capacity_row.add_theme_constant_override("separation", 8)
	column.add_child(capacity_row)
	var capacity_minus := _button("−", 80, 54)
	capacity_row.add_child(capacity_minus)
	rules_capacity = SpinBox.new()
	rules_capacity.min_value = 0
	rules_capacity.max_value = 64
	rules_capacity.step = 1
	rules_capacity.custom_minimum_size = Vector2(250, 54)
	rules_capacity.value_changed.connect(func(_value: float): _refresh_personal_rules_feedback())
	rules_capacity.get_line_edit().add_theme_font_size_override("font_size", 20)
	capacity_row.add_child(rules_capacity)
	var capacity_plus := _button("+", 80, 54)
	capacity_row.add_child(capacity_plus)
	capacity_minus.pressed.connect(func(): rules_capacity.value -= 1)
	capacity_plus.pressed.connect(func(): rules_capacity.value += 1)
	rules_capacity_buttons = [capacity_minus, capacity_plus]
	rules_capacity_summary = _label("", 18, Color("72e08f"))
	rules_capacity_summary.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	column.add_child(rules_capacity_summary)
	column.add_child(_label(_t("army.personal.if_defeated"), 18, Color("e6b86d")))
	rules_defeat = _defeat_choice()
	column.add_child(rules_defeat)
	rules_feedback_label = _label("", 19, Color("ff7a83"))
	rules_feedback_label.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	rules_feedback_label.hide()
	column.add_child(rules_feedback_label)
	rules_apply_button = _button(_t("army.personal.apply"), 670, 60)
	rules_apply_button.pressed.connect(_apply_personal_rules)
	column.add_child(rules_apply_button)
	var cancel := _button(_t("army.back"), 670, 60)
	cancel.pressed.connect(func(): rules_layer.visible = false)
	column.add_child(cancel)


func _open_personal_rules() -> void:
	if not _commit_visible_member(false):
		return
	var member := _current_member()
	var role := _unit_type(str(member.get("unitTypeId", "")))
	rules_starting_level.value = int(member.get("startingLevel", 1))
	rules_starting_level.get_line_edit().text = str(int(rules_starting_level.value))
	rules_fixed_stats.set_pressed_no_signal(bool(member.get("fixedStartingStats", false)))
	rules_affinity_ids = member.get("weaponAffinityTypeIds", _role_weapon_affinities(role)).duplicate()
	rules_weapon_ids = member.get("startingWeaponIds", role.get("startingWeaponIds", [])).duplicate()
	rules_personal_affinities.set_pressed_no_signal(member.has("weaponAffinityTypeIds"))
	rules_personal_kit.set_pressed_no_signal(member.has("startingWeaponIds"))
	rules_personal_capacity.set_pressed_no_signal(member.has("carryCapacity"))
	rules_capacity.set_value_no_signal(int(member.get("carryCapacity", role.get("carryCapacity", 5))))
	rules_affinities.disabled = not rules_personal_affinities.button_pressed
	rules_weapons.disabled = not rules_personal_kit.button_pressed
	_fill_multi_choice(rules_affinities, project.get("weaponTypes", []), rules_affinity_ids, _t("army.personal.affinities"), _refresh_personal_rules_feedback)
	_fill_multi_choice(rules_weapons, project.get("weapons", []), rules_weapon_ids, _t("army.personal.kit"), _refresh_personal_rules_feedback)
	_select_metadata(rules_defeat, str(member.get("defeatPolicy", "inherit")))
	_refresh_personal_rules_feedback()
	rules_layer.visible = true


func _enable_member_inventory() -> void:
	var updated: Dictionary = compiler.set_campaign_inventory_mode(source, str(_current_campaign().get("id", "")), "carried")
	if not updated.ok:
		_set_form_feedback(rules_feedback_label, _t("inventory.refused", {"detail": _diagnostic_detail(updated)}), true)
		if InventoryEditor.has_shared_supplies(_current_campaign()):
			_set_form_feedback(rules_feedback_label, _t("inventory.remove_shared_supplies"), true)
		return
	_accept_role_project(JSON.parse_string(str(updated.source)), _t("inventory.saved_draft"))
	_refresh_personal_rules_feedback()


func _apply_personal_rules() -> void:
	_refresh_personal_rules_feedback()
	if rules_apply_button.disabled:
		_reveal_form_feedback(rules_feedback_label)
		return
	var member := _current_member()
	var rules: Dictionary = {}
	rules_starting_level.apply()
	if rules_starting_level.value > 1:
		rules["startingLevel"] = int(rules_starting_level.value)
	if rules_fixed_stats.button_pressed:
		rules["fixedStartingStats"] = true
	if rules_personal_affinities.button_pressed:
		rules["weaponAffinityTypeIds"] = rules_affinity_ids.duplicate()
	if rules_personal_kit.button_pressed:
		rules["startingWeaponIds"] = rules_weapon_ids.duplicate()
	if rules_personal_capacity.button_pressed:
		rules["carryCapacity"] = int(rules_capacity.value)
	var policy := _selected_metadata(rules_defeat)
	if policy != "inherit":
		rules["defeatPolicy"] = policy
	var updated: Dictionary = compiler.set_campaign_member_rules(
		source, str(_current_campaign().get("id", "")), str(member.get("id", "")), JSON.stringify(rules)
	)
	if not updated.ok:
		_set_status(_t("army.personal.invalid", {"detail": _diagnostic_detail(updated)}), true)
		return
	_push_history(undo_stack, source)
	redo_stack.clear()
	source = str(updated.source)
	dirty = source != saved_source
	_read_source()
	_collect_members()
	_refresh_members()
	rules_layer.visible = false
	_set_status(_t("army.personal.saved"), false)

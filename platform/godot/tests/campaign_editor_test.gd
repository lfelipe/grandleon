# SPDX-License-Identifier: MIT
extends SceneTree

const ProjectLibrary = preload("res://scripts/creator/project_library.gd")

var failures := 0


func _init() -> void:
	call_deferred("_run")


func _run() -> void:
	var library = ProjectLibrary.new()
	var template := FileAccess.get_file_as_string(
		"res://content/templates/starter_campaign.json"
	)
	var created: Dictionary = library.create_project("A Clear Road", template)
	_expect("starter campaign created", created.ok, true)
	if not created.ok:
		quit(1)
		return
	var localization: Node = root.get_node("Localization")
	var prior_language := str(localization.call("current_language"))
	localization.call("select_language", "pt-BR", false)
	var creator_context = root.get_node("CreatorContext")
	creator_context.open_project(created.id)
	var packed: PackedScene = load("res://campaign_editor.tscn")
	var editor = packed.instantiate()
	root.add_child(editor)
	current_scene = editor
	await process_frame
	await process_frame
	var starter_source: String = editor.source
	var screenshot_path := _argument_path("--screenshot=")
	if not screenshot_path.is_empty():
		for frame in 12:
			await process_frame
		get_root().get_texture().get_image().save_png(screenshot_path)
		print("campaign outline capture saved: %s" % screenshot_path)
		quit()
		return
	var outcomes_screenshot_path := _argument_path("--outcomes-screenshot=")
	if not outcomes_screenshot_path.is_empty():
		editor._open_outcomes("first_battle")
		for frame in 12:
			await process_frame
		get_root().get_texture().get_image().save_png(outcomes_screenshot_path)
		print("campaign outcomes capture saved: %s" % outcomes_screenshot_path)
		quit()
		return
	var compound_screenshot_path := _argument_path("--compound-screenshot=")
	if not compound_screenshot_path.is_empty():
		editor._open_outcomes("first_battle")
		editor._open_compound()
		editor._add_compound_condition()
		editor._select_metadata(editor.compound_kind, "defeat")
		editor._update_compound_condition()
		for frame in 12:
			await process_frame
		get_root().get_texture().get_image().save_png(compound_screenshot_path)
		print("multiple requirements capture saved: %s" % compound_screenshot_path)
		quit()
		return
	var add_route_screenshot_path := _argument_path("--add-route-screenshot=")
	if not add_route_screenshot_path.is_empty():
		editor._open_outcomes("first_battle")
		editor._open_add_route()
		for frame in 12:
			await process_frame
		get_root().get_texture().get_image().save_png(add_route_screenshot_path)
		print("campaign route choices capture saved: %s" % add_route_screenshot_path)
		quit()
		return
	var branch_screenshot_path := _argument_path("--branch-screenshot=")
	if not branch_screenshot_path.is_empty():
		editor._open_outcomes("first_battle")
		editor._open_add_route()
		editor._choose_new_branch()
		for frame in 12:
			await process_frame
		get_root().get_texture().get_image().save_png(branch_screenshot_path)
		print("campaign playable branch capture saved: %s" % branch_screenshot_path)
		quit()
		return

	_expect("project opens in campaign outline", editor.project_id, created.id)
	_expect(
		"Campaign Outline uses the selected editor language",
		editor.title_label.text,
		"A CLEAR ROAD  /  FIRST ADVENTURE  /  CAMPANHA"
	)
	_expect(
		"Portuguese Campaign subtitle is visible",
		_tree_has_text(editor, "Construa a aventura, um capítulo jogável de cada vez."),
		true
	)
	_expect(
		"Portuguese route search guidance is visible",
		editor.route_filter.placeholder_text,
		"Buscar capítulos, batalhas, mapas ou finais…"
	)
	_expect(
		"long Portuguese player guidance wraps",
		editor.player_mode_help.autowrap_mode,
		TextServer.AUTOWRAP_WORD_SMART
	)
	_expect(
		"diagnostic summary routes a named role without exposing its id",
		editor._diagnostic_summary({
			"diagnostics": [{
				"screen": "army",
				"subject": "Wayfarer",
				"field": "class_id",
				"code": "missing_reference",
			}]
		}),
		"CORRIGIR EM EXPANDIR O EXÉRCITO  /  WAYFARER  /  FUNÇÃO  /  MISSING REFERENCE"
	)
	_expect("fix action stays hidden until testing finds an issue", editor.fix_button.visible, false)
	var map_target: Dictionary = editor._map_target_for_diagnostic({
		"category": "encounters",
		"owner_id": editor.compiler.stable_source_id("first_adventure/first_battle"),
	})
	_expect("diagnostic recovery resolves the exact map", str(map_target.map_id), "first_crossing")
	_expect("diagnostic recovery resolves the exact battle", str(map_target.node_id), "first_battle")
	var other_campaign: Dictionary = editor.campaign.duplicate(true)
	other_campaign.id = "alternate_review"
	editor.project.campaigns.append(other_campaign)
	var other_target: Dictionary = editor._map_target_for_diagnostic({
		"category": "encounters",
		"owner_id": editor.compiler.stable_source_id("alternate_review/first_battle"),
	})
	_expect("diagnostic recovery resolves the exact campaign when maps and battle IDs are shared",
		str(other_target.campaign_id), "alternate_review")
	_expect("diagnostic recovery keeps the shared battle ID", str(other_target.node_id), "first_battle")
	editor.project.campaigns.pop_back()
	_expect(
		"diagnostic summary names a map object and cell",
		editor._diagnostic_summary({
			"diagnostics": [{
				"screen": "map",
				"subject": "First Battle",
				"object": "North Raider",
				"field": "placements",
				"x": 6,
				"y": 2,
				"code": "invalid_placement",
			}]
		}),
		"CORRIGIR EM MAPA E BATALHA  /  FIRST BATTLE  /  NORTH RAIDER  /  CÉLULA 6, 2  /  POSIÇÃO INICIAL  /  INVALID PLACEMENT"
	)
	_expect("starter route has story battle and ending", editor.route.size(), 3)
	_expect("first editable chapter receives controller focus", editor.first_button.has_focus(), true)
	_expect(
		"starter lets players choose their local player count",
		str(editor.player_mode_select.get_item_metadata(editor.player_mode_select.selected)),
		"choice"
	)
	_expect("choice campaign offers a solo preview", editor.test_one_button.disabled, false)
	_expect("choice campaign offers a two-player preview", editor.test_two_button.disabled, false)
	_expect("battle row offers its own solo test", editor.battle_test_one_buttons.has("first_battle"), true)
	_expect("battle row offers its own co-op test", editor.battle_test_two_buttons.has("first_battle"), true)
	_expect("battle row solo test follows campaign policy", editor.battle_test_one_buttons.first_battle.disabled, false)
	_expect("battle row co-op test sees its Player 2 hero", editor.battle_test_two_buttons.first_battle.disabled, false)
	var filter_source: String = editor.source
	var filter_dirty: bool = editor.dirty
	editor.route_filter.text = "crossing"
	editor._filter_route(editor.route_filter.text)
	_expect("route search finds a battle by human name", editor.node_buttons.has("first_battle"), true)
	_expect("route search hides nonmatching story", editor.node_buttons.has("first_steps"), false)
	_expect("route search preserves exact campaign identity", str(editor.campaign.id), "first_adventure")
	_expect("route search preserves source", editor.source, filter_source)
	_expect("route search preserves unsaved state", editor.dirty, filter_dirty)
	editor.route_filter.text = "nothing matches this"
	editor._filter_route(editor.route_filter.text)
	_expect("route search can show an empty result", editor.node_buttons.is_empty(), true)
	editor.route_filter.text = ""
	editor._filter_route(editor.route_filter.text)
	_expect("clearing route search restores battle actions", editor.node_buttons.has("first_battle"), true)
	editor._open_dependency_review("campaign", "first_adventure", editor.campaign_dependency_button)
	_expect("campaign where-used review names the selected campaign", editor.dependency_heading.text.contains("FIRST ADVENTURE"), true)
	_expect("only campaign cannot be deleted", editor.dependency_confirm_button.disabled, true)
	_expect("only campaign deletion is refused", editor._confirm_dependency_delete(), false)
	editor._close_dependency_review()
	editor._open_dependency_review(
		"battle", "first_battle", editor.battle_dependency_buttons.first_battle
	)
	_expect("battle where-used review names the battle", editor.dependency_heading.text.contains("HOLD THE CROSSING"), true)
	_expect("battle where-used review names its real route", editor.dependency_uses.text.contains("First Adventure"), true)
	_expect("used battle cannot be deleted", editor.dependency_confirm_button.disabled, true)
	_expect("used battle deletion is refused", editor._confirm_dependency_delete(), false)
	editor._close_dependency_review()
	editor.dependency_category = "theme"
	editor.dependency_id = "woodland"
	_expect("shared content deletion fails closed", editor._confirm_dependency_delete(), false)
	editor.dependency_category = "battle"
	editor.dependency_id = "missing_battle"
	_expect("missing battle deletion fails closed", editor._confirm_dependency_delete(), false)
	editor._open_new_campaign()
	_expect("add-campaign flow opens by name", editor.new_campaign_layer.visible, true)
	_expect("new campaign name receives focus", editor.new_campaign_name.has_focus(), true)
	editor.new_campaign_name.text = "Second Adventure"
	editor._create_new_campaign()
	_expect("campaign outline lists every campaign", editor.campaign_select.item_count, 2)
	_expect("new campaign is selected explicitly", str(editor.campaign.id), "campaign_2")
	_expect("campaign selection is shared with the other editors", creator_context.campaign_id, "campaign_2")
	_expect("new campaign starts from a working route", str(editor.route[1].name), "Hold the Crossing")
	editor._select_metadata(editor.player_mode_select, "one")
	editor._change_player_mode(editor.player_mode_select.selected)
	var independently_edited: Dictionary = _parse(editor.source)
	_expect("first campaign is not silently edited", str(independently_edited.campaigns[0].playerMode), "choice")
	_expect("selected campaign receives its player policy", str(independently_edited.campaigns[1].playerMode), "one")
	var before_review: String = library.load_source(created.id).source
	var review_undo: Array[String] = editor.undo_stack.duplicate()
	var review_nodes: Array = editor.campaign.flow.nodes
	var original_node_count := review_nodes.size()
	var review_maps: Array = editor.project.maps
	var review_map: Dictionary = review_maps[0]
	var original_width: int = review_map.width
	var original_height: int = review_map.height
	review_map.width = 33
	review_map.height = 24
	var alternate_map := {"id": "review_deep_crossing", "name": "Deep Crossing", "width": 32,
		"height": 24, "surroundings": {"mode": "continue", "depth": 8}}
	review_maps.append(alternate_map)
	var review_transitions: Array = review_nodes[1].transitions
	review_transitions.append({"targetNodeId": "review_deep_battle"})
	review_nodes.append({"id": "review_deep_battle", "name": "Deep Battle", "kind": "encounter",
		"mapId": alternate_map.id, "transitions": []})
	for index in 20:
		review_nodes.append({"id": "review_ending_%d" % index, "name": "Draft ending %d" % index,
			"kind": "terminal", "transitions": []})
	editor.review_button.pressed.emit()
	await process_frame
	_expect("campaign review opens from the outline", editor.review_dialog.visible, true)
	_expect("review uses the selected editor language", editor.review_dialog.title, "Revisão da campanha")
	_expect("review preserves the selected campaign", str(editor.campaign.id), "campaign_2")
	var map_actions := 0
	var second_budget_visible := false
	var ending_action: Button
	for row: Node in editor.review_rows.get_children():
		var detail := row.get_child(0) as Label
		if detail.text.contains("Draft ending 0") and row.get_child_count() == 2:
			ending_action = row.get_child(1) as Button
		if _tree_has_text(row, editor._t("campaign.review.open_map")):
			map_actions += 1
			second_budget_visible = second_budget_visible or (
				detail.text.contains("Deep Battle") and detail.text.contains("exterior cells"))
	_expect("campaign review links both reachable map constraints", map_actions, 2)
	_expect("campaign review names the alternate battle's exterior budget", second_budget_visible, true)
	var review_scroll := editor.review_rows.get_parent() as ScrollContainer
	review_scroll.scroll_vertical = int(review_scroll.get_v_scroll_bar().max_value)
	_expect("the long report scrolls", review_scroll.scroll_vertical > 0, true)
	_expect("review offers an action for the detached ending", ending_action != null, true)
	if ending_action != null:
		ending_action.pressed.emit()
		_expect("review stays open until the button event finishes", editor.review_dialog.visible, true)
	await process_frame
	_expect("the detached ending action closes the review", editor.review_dialog.visible, false)
	editor.review_button.pressed.emit()
	await process_frame
	_expect("reopening review starts at its first row", review_scroll.scroll_vertical, 0)
	editor.review_dialog.get_ok_button().pressed.emit()
	await process_frame
	review_nodes.resize(original_node_count)
	review_transitions.pop_back()
	review_maps.pop_back()
	review_map.width = original_width
	review_map.height = original_height
	_expect("review has a close action", editor.review_dialog.visible, false)
	_expect("review preserves the unsaved changes", editor.dirty, true)
	_expect("review preserves undo history", editor.undo_stack, review_undo)
	_expect("opening review preserves the on-disk project", library.load_source(created.id).source, before_review)
	_exercise_unused_battle_delete(editor)
	var first_campaign_before_delete: Dictionary = _parse(editor.source).campaigns[0].duplicate(true)
	var campaign_delete_undo_size: int = editor.undo_stack.size()
	editor._open_dependency_review("campaign", "campaign_2", editor.campaign_dependency_button)
	_expect("unused campaign can reach explicit confirmation", editor.dependency_confirm_button.disabled, false)
	_expect("campaign deletion names the next explicit campaign", editor.dependency_summary.text.contains("First Adventure"), true)
	_expect("unused campaign deletion succeeds", editor._confirm_dependency_delete(), true)
	_expect("campaign deletion is exactly one undo operation", editor.undo_stack.size(), campaign_delete_undo_size + 1)
	_expect("campaign deletion preserves the other campaign", _parse(editor.source).campaigns[0], first_campaign_before_delete)
	_expect("campaign deletion keeps one valid campaign", _parse(editor.source).campaigns.size(), 1)
	_expect("campaign deletion explicitly selects the named survivor", str(editor.campaign.id), "first_adventure")
	_expect("campaign deletion updates shared selection explicitly", creator_context.campaign_id, "first_adventure")
	_expect("campaign deletion candidate compiles", editor.compiler.compile_source_json(editor.source).ok, true)
	editor._undo()
	_expect("campaign delete undo restores only the deleted campaign", _parse(editor.source).campaigns.size(), 2)
	_expect("undo does not silently jump back to the restored campaign", str(editor.campaign.id), "first_adventure")
	editor._select_metadata(editor.campaign_select, "campaign_2")
	editor._change_campaign(editor.campaign_select.selected)
	_expect("author can explicitly return to restored campaign", str(editor.campaign.id), "campaign_2")
	editor._undo()
	editor._undo()
	_expect("new campaign creation is one undoable operation", _parse(editor.source).campaigns.size(), 1)
	editor._redo()
	_expect("new campaign creation is redoable", _parse(editor.source).campaigns.size(), 2)
	editor.source = starter_source
	editor.saved_source = starter_source
	editor.undo_stack.clear()
	editor.redo_stack.clear()
	editor.dirty = false
	_expect("single-campaign fixture restores after selector test", editor._read_source(), true)
	editor._collect_route()
	editor._refresh_route()
	_expect(
		"two-player guidance confirms every battle has an owner",
		editor.player_mode_help.text.contains("Cada batalha dá um personagem ao Jogador 2"),
		true
	)
	var ready_campaign: Dictionary = editor.campaign
	var campaign_without_player_two := ready_campaign.duplicate(true)
	campaign_without_player_two.flow.nodes[1].placements[1].erase("player")
	editor.campaign = campaign_without_player_two
	editor._refresh_player_mode()
	_expect(
		"missing Player 2 ownership disables the co-op preview",
		editor.test_two_button.disabled,
		true
	)
	_expect(
		"missing Player 2 ownership disables that battle's co-op test",
		editor.battle_test_two_buttons.first_battle.disabled,
		true
	)
	_expect(
		"missing Player 2 ownership names the affected battle",
		editor.player_mode_help.text.contains("Hold the Crossing"),
		true
	)
	editor.campaign = ready_campaign
	editor._refresh_player_mode()
	_expect(
		"restoring Player 2 ownership restores that battle's co-op test",
		editor.battle_test_two_buttons.first_battle.disabled,
		false
	)
	editor._select_metadata(editor.player_mode_select, "two")
	editor._change_player_mode(editor.player_mode_select.selected)
	_expect("campaign can require two players", str(_parse(editor.source).campaigns[0].playerMode), "two")
	_expect("two-player campaign disables solo preview", editor.test_one_button.disabled, true)
	_expect("two-player campaign keeps co-op preview", editor.test_two_button.disabled, false)
	editor._undo()
	_expect("player-count choice is undoable", str(_parse(editor.source).campaigns[0].playerMode), "choice")
	editor._redo()
	_expect("player-count choice is redoable", str(_parse(editor.source).campaigns[0].playerMode), "two")
	editor._select_metadata(editor.player_mode_select, "choice")
	editor._change_player_mode(editor.player_mode_select.selected)
	_expect("campaign can restore launch-time choice", str(_parse(editor.source).campaigns[0].playerMode), "choice")
	_expect("campaign outline keeps PC target visible", editor.target_budget_label.text.contains("PC PRONTO"), true)
	_expect("campaign outline shows Nintendo 64 fielded impact", editor.target_budget_label.text.contains("N64 5 / 48"), true)
	_expect("campaign outline shows PlayStation fielded impact", editor.target_budget_label.text.contains("PS1 5 / 48"), true)
	if editor.route.size() == 3:
		_expect("route begins with story", str(editor.route[0].kind), "story")
		_expect("route continues to battle", str(editor.route[1].kind), "encounter")
		_expect("route finishes at ending", str(editor.route[2].kind), "terminal")
	_expect("linear starter has no alternate outcomes", editor.other_nodes.size(), 0)
	_expect(
		"story chapter explains its action",
		editor._node_text(editor.route[0], 0, false).contains("ESCREVER CONVERSA"),
		true
	)
	_expect(
		"battle chapter explains co-op readiness",
		editor._node_text(editor.route[1], 1, false).contains("PRONTO PARA 2 JOGADORES"),
		true
	)
	_expect(
		"ending is visibly terminal",
		editor._node_text(editor.route[2], 0, false).contains("A CAMPANHA TERMINA AQUI"),
		true
	)
	_expect("ending row opens instead of looking disabled", editor.node_buttons.chapter_complete.disabled, false)
	editor._open_terminal_node(editor.route[2])
	_expect("ending editor opens from its outline row", editor.ending_layer.visible, true)
	_expect("ending editor starts with the player-facing name", editor.ending_name.text, "The Road Opens")
	_expect("ending name receives focus", editor.ending_name.has_focus(), true)
	editor.ending_name.text = "The Bright Road"
	editor._create_ending()
	_expect("ending name changes without changing its identity", str(_parse(editor.source).campaigns[0].flow.nodes[2].name), "The Bright Road")
	_expect("ending rename keeps its hidden identity", str(_parse(editor.source).campaigns[0].flow.nodes[2].id), "chapter_complete")
	editor._undo()
	_expect("ending rename is undoable", str(_parse(editor.source).campaigns[0].flow.nodes[2].name), "The Road Opens")
	editor._redo()
	_expect("ending rename is redoable", str(_parse(editor.source).campaigns[0].flow.nodes[2].name), "The Bright Road")
	var talkable: Dictionary = editor.compiler.set_placement_talkable(
		editor.source, "first_adventure", "first_battle", "raider_north", true
	)
	_expect("campaign fixture can make a visible opponent talkable", talkable.ok, true)
	if talkable.ok:
		editor.source = str(talkable.source)
		editor._read_source()
		editor.dirty = editor.source != editor.saved_source
		editor._collect_route()
		editor._refresh_route()
		editor._update_actions()
	_expect("story chapter exposes outcomes beside its editor", editor.outcome_buttons.has("first_steps"), true)
	_expect("battle chapter exposes outcomes beside its editor", editor.outcome_buttons.has("first_battle"), true)
	editor._open_outcomes("first_battle")
	await process_frame
	_expect("outcome editor opens for one chapter", editor.outcome_layer.visible, true)
	_expect("outcome editor starts on the named route", editor.outcome_select.has_focus(), true)
	_expect("starter battle has one route", editor.outcome_select.item_count, 1)
	_expect("starter route begins unconditional", str(editor.outcome_condition.get_item_metadata(editor.outcome_condition.selected)), "always")
	_expect("starter route names its ending", str(editor.outcome_target.get_item_metadata(editor.outcome_target.selected)), "chapter_complete")
	_expect("talkable character becomes a named outcome choice", editor.outcome_flag.item_count, 1)
	_expect("Talk choice uses a visible character name", editor.outcome_flag.get_item_text(0).contains("RAIDER"), true)
	_expect("Talk choice hides generated memory identity", editor.outcome_flag.get_item_text(0).contains("talk_"), false)
	_expect(
		"unrelated boolean world state remains an advanced imported condition",
		editor._outcome_condition_kind({
			"when": {
				"kind": "worldFlagEquals",
				"flagId": "another_story_fact",
				"value": true,
			}
		}),
		"advanced"
	)
	editor._select_metadata(editor.outcome_condition, "talked")
	editor._refresh_outcome_fields()
	editor._apply_outcome()
	var with_talk_route: Dictionary = _parse(editor.source)
	_expect("Talk outcome reaches portable world state", str(with_talk_route.campaigns[0].flow.nodes[1].transitions[0].when.kind), "worldFlagEquals")
	_expect("Talk outcome checks the conversation happened", bool(with_talk_route.campaigns[0].flow.nodes[1].transitions[0].when.value), true)
	_expect("Talk outcome remains playable", editor.compiler.compile_source_json(editor.source).ok, true)
	editor._open_compound()
	await process_frame
	_expect("multiple requirements open on one focused screen", editor.compound_layer.visible, true)
	_expect("existing simple requirement is retained", editor.compound_conditions.size(), 1)
	_expect("requirement list receives controller focus", editor.compound_select.has_focus(), true)
	editor._add_compound_condition()
	_expect("a second named requirement can be added", editor.compound_conditions.size(), 2)
	editor._select_metadata(editor.compound_mode, "all")
	editor._apply_compound()
	var with_all_requirements: Dictionary = _parse(editor.source)
	_expect("all requirements use the portable combinator", str(with_all_requirements.campaigns[0].flow.nodes[1].transitions[0].when.kind), "all")
	_expect("all requirements retain both predicates", with_all_requirements.campaigns[0].flow.nodes[1].transitions[0].when.conditions.size(), 2)
	_expect("all requirements remain playable", editor.compiler.compile_source_json(editor.source).ok, true)
	editor._undo()
	editor._refresh_outcome_layer()
	editor._open_compound()
	editor._add_compound_condition()
	editor._select_metadata(editor.compound_mode, "any")
	editor._change_compound_mode()
	editor._apply_compound()
	var with_any_requirements: Dictionary = _parse(editor.source)
	_expect("any requirements use the portable combinator", str(with_any_requirements.campaigns[0].flow.nodes[1].transitions[0].when.kind), "any")
	_expect("any requirements remain playable", editor.compiler.compile_source_json(editor.source).ok, true)
	editor._undo()
	editor._refresh_outcome_layer()
	editor._open_compound()
	editor._select_metadata(editor.compound_mode, "not")
	editor._change_compound_mode()
	editor._apply_compound()
	var with_not_requirement: Dictionary = _parse(editor.source)
	_expect("one named requirement can be negated", str(with_not_requirement.campaigns[0].flow.nodes[1].transitions[0].when.kind), "not")
	_expect("negated requirement remains playable", editor.compiler.compile_source_json(editor.source).ok, true)
	editor._undo()
	editor._refresh_outcome_layer()
	editor._undo()
	editor._open_outcomes("first_battle")
	editor._open_add_route()
	await process_frame
	_expect("adding a route uses one focused choice screen", editor.add_route_layer.visible, true)
	_expect("existing destination is the first route choice", editor.add_existing_button.has_focus(), true)
	_expect("a goal battle can create a playable alternate path", editor.add_branch_button.disabled, false)
	editor._close_add_route()
	editor._select_metadata(editor.outcome_condition, "victory")
	editor._refresh_outcome_fields()
	editor._apply_outcome()
	var with_victory: Dictionary = _parse(editor.source)
	_expect("goal outcome reaches portable flow", str(with_victory.campaigns[0].flow.nodes[1].transitions[0].when.kind), "objectiveResult")
	_expect("goal outcome records victory", str(with_victory.campaigns[0].flow.nodes[1].transitions[0].when.result), "victory")
	_expect("outcome edit enables explicit save", editor.save_button.disabled, false)
	editor._close_outcomes()
	await process_frame
	_expect("closing outcomes returns to its chapter action", editor.outcome_buttons.first_battle.has_focus(), true)
	editor._undo()
	_expect("outcome change is undoable", _parse(editor.source).campaigns[0].flow.nodes[1].transitions[0].has("when"), false)
	editor._redo()
	_expect("outcome change is redoable", str(_parse(editor.source).campaigns[0].flow.nodes[1].transitions[0].when.result), "victory")
	editor._open_outcomes("first_battle")
	editor._open_add_route()
	editor._choose_existing_route()
	var with_branch: Dictionary = _parse(editor.source)
	_expect("add outcome creates a second route", with_branch.campaigns[0].flow.nodes[1].transitions.size(), 2)
	_expect("second goal route complements victory", str(with_branch.campaigns[0].flow.nodes[1].transitions[1].when.result), "defeat")
	_expect("new outcome receives hidden stable identity", str(with_branch.campaigns[0].flow.nodes[1].transitions[1].id), "outcome_1")
	editor._select_metadata(editor.outcome_target, "first_steps")
	editor._apply_outcome()
	_expect("outcome destination is editable by name", str(_parse(editor.source).campaigns[0].flow.nodes[1].transitions[1].targetNodeId), "first_steps")
	editor._move_outcome(-1)
	var reordered: Dictionary = _parse(editor.source)
	_expect("outcome can move earlier", str(reordered.campaigns[0].flow.nodes[1].transitions[0].id), "outcome_1")
	_expect("first-match order normalizes priority", int(reordered.campaigns[0].flow.nodes[1].transitions[0].priority), 0)
	editor._move_outcome(1)
	editor._remove_outcome()
	_expect("outcome can be removed without deleting chapter", _parse(editor.source).campaigns[0].flow.nodes[1].transitions.size(), 1)
	_expect("last route cannot be accidentally removed", editor.outcome_remove_button.disabled, true)
	editor._open_add_route()
	editor._choose_new_branch()
	_expect("playable chapter asks only for its name", editor.branch_layer.visible, true)
	_expect("playable chapter name receives focus", editor.branch_name.has_focus(), true)
	editor.branch_name.text = "The Fallen Road"
	editor._create_branch()
	var with_playable_branch: Dictionary = _parse(editor.source)
	_expect("playable branch adds a story and battle", with_playable_branch.campaigns[0].flow.nodes.size(), 5)
	_expect("playable branch adds a fresh map", with_playable_branch.maps.size(), 2)
	_expect("playable branch keeps the original result", str(with_playable_branch.campaigns[0].flow.nodes[1].transitions[0].when.result), "victory")
	_expect("playable branch uses the complementary result", str(with_playable_branch.campaigns[0].flow.nodes[1].transitions[1].when.result), "defeat")
	_expect("playable branch receives a hidden story identity", str(with_playable_branch.campaigns[0].flow.nodes[2].id), "chapter_1_story")
	_expect("playable branch receives a hidden battle identity", str(with_playable_branch.campaigns[0].flow.nodes[3].id), "chapter_1_battle")
	_expect("playable branch copies the working battle setup", with_playable_branch.campaigns[0].flow.nodes[3].placements.size(), with_playable_branch.campaigns[0].flow.nodes[1].placements.size())
	_expect("playable branch rejoins the selected destination", str(with_playable_branch.campaigns[0].flow.nodes[3].transitions[0].targetNodeId), "chapter_complete")
	_expect("playable branch appears outside the main path", editor.other_nodes.size(), 2)
	editor._undo()
	_expect("playable branch is one undo", _parse(editor.source).campaigns[0].flow.nodes.size(), 3)
	_expect("playable branch undo removes its map", _parse(editor.source).maps.size(), 1)
	editor._redo()
	_expect("playable branch is redoable", _parse(editor.source).campaigns[0].flow.nodes.size(), 5)
	editor._undo()
	editor._refresh_outcome_layer()
	editor._open_add_route()
	editor._choose_new_ending()
	_expect("new ending opens inside chapter flow", editor.ending_layer.visible, true)
	_expect("new ending begins with its name", editor.ending_name.has_focus(), true)
	editor.ending_name.text = "The Road Falls"
	editor._create_ending()
	var with_ending: Dictionary = _parse(editor.source)
	_expect("new ending adds a terminal chapter", with_ending.campaigns[0].flow.nodes.size(), 4)
	_expect("new ending receives hidden stable identity", str(with_ending.campaigns[0].flow.nodes[3].id), "ending_1")
	_expect("new ending keeps its player-facing name", str(with_ending.campaigns[0].flow.nodes[3].name), "The Road Falls")
	_expect("new ending is connected atomically", str(with_ending.campaigns[0].flow.nodes[1].transitions[1].targetNodeId), "ending_1")
	_expect("new ending complements the victory route", str(with_ending.campaigns[0].flow.nodes[1].transitions[1].when.result), "defeat")
	editor._close_outcomes()
	editor._undo()
	_expect("ending and route are one undo", _parse(editor.source).campaigns[0].flow.nodes.size(), 3)
	_expect("ending undo removes its route", _parse(editor.source).campaigns[0].flow.nodes[1].transitions.size(), 1)
	editor._redo()
	_expect("ending and route are redoable", _parse(editor.source).campaigns[0].flow.nodes.size(), 4)
	editor._save()
	var stored: Dictionary = library.load_source(created.id)
	_expect("saved campaign flow reopens", stored.ok, true)
	if stored.ok:
		_expect("saved outcome condition persists", str(stored.project.campaigns[0].flow.nodes[1].transitions[0].when.result), "victory")
		_expect("saved alternate ending persists", str(stored.project.campaigns[0].flow.nodes[3].name), "The Road Falls")
		_expect("saved outcome flow still compiles", editor.compiler.compile_source_json(stored.source).ok, true)

	var out_of_order := _parse(editor.source)
	var victory: Dictionary = out_of_order.campaigns[0].flow.nodes[1].transitions[0]
	var defeat: Dictionary = out_of_order.campaigns[0].flow.nodes[1].transitions[1]
	victory.priority = 20
	defeat.priority = 30
	var first_victory := victory.duplicate(true)
	first_victory.id = "first_victory"
	first_victory.priority = 10
	var fallback := {"id": "default_fallback", "targetNodeId": str(victory.targetNodeId), "priority": 0}
	out_of_order.campaigns[0].flow.nodes[1].transitions = [fallback, victory, first_victory, defeat]
	editor.source = JSON.stringify(out_of_order)
	editor._read_source()
	editor._open_outcomes("first_battle", str(defeat.id))
	_expect("the outcome picker lists actual priority first", editor.outcome_select.get_item_metadata(0), "first_victory")
	_expect("fallback displays last even with a low numeric priority", editor.outcome_select.get_item_metadata(3), "default_fallback")
	editor._remove_outcome()
	var surviving_routes: Array = _parse(editor.source).campaigns[0].flow.nodes[1].transitions
	_expect("removal keeps every surviving priority", surviving_routes.map(func(route: Dictionary) -> int: return int(route.priority)), [0, 20, 10])
	editor._select_metadata(editor.outcome_select, "default_fallback")
	editor._refresh_selected_outcome()
	_expect("unconditional fallback cannot move before conditions", editor.outcome_earlier_button.disabled, true)
	editor._undo()
	editor.source = stored.source
	editor._read_source()
	editor._close_outcomes()

	var branch_nodes: Array = [
		{
			"id": "battle",
			"transitions": [
				{"targetNodeId": "defeat", "priority": 2},
				{"targetNodeId": "victory", "priority": 0},
			],
		},
		{"id": "victory", "transitions": []},
		{"id": "defeat", "transitions": []},
	]
	var primary: Array[Dictionary] = editor._primary_route(branch_nodes, "battle")
	_expect("primary route follows the highest-priority outcome", primary.size(), 2)
	if primary.size() == 2:
		_expect("primary route chooses victory", str(primary[1].id), "victory")

	var post_flow_source: String = editor.source
	var second_chapter: Dictionary = editor.compiler.add_campaign_chapter(
		starter_source, "first_adventure", "first_battle",
		"chapter_2_map", "Chapter Two",
		"chapter_2_story", "Before Chapter Two",
		"chapter_2_battle", "Chapter Two Battle", "grass"
	)
	_expect("chapter-order fixture adds a second chapter", second_chapter.ok, true)
	if second_chapter.ok:
		var third_chapter: Dictionary = editor.compiler.add_campaign_chapter(
			second_chapter.source, "first_adventure", "chapter_2_battle",
			"chapter_3_map", "Chapter Three",
			"chapter_3_story", "Before Chapter Three",
			"chapter_3_battle", "Chapter Three Battle", "grass"
		)
		_expect("chapter-order fixture adds a third chapter", third_chapter.ok, true)
		if third_chapter.ok:
			var later_project := _parse(str(third_chapter.source))
			# Prove direct testing can reach a later battle whose co-op hero
			# normally joins only after an earlier chapter.
			later_project.campaigns[0].roster[1]["joinNodeId"] = "chapter_2_story"
			editor.source = JSON.stringify(
				editor._integer_numbers(later_project), "  ", true
			) + "\n"
			editor._read_source()
			editor._collect_route()
			editor._refresh_route()
			editor._update_actions()
			_expect("three complete chapters are recognized", editor._chapter_pairs().size(), 3)
			_expect("chapter order stays out of each chapter row", editor.chapter_order_button != null, true)
			editor._open_chapter_order()
			_expect("chapter order uses one focused screen", editor.chapter_order_layer.visible, true)
			_expect("chapter choice receives controller focus", editor.chapter_order_select.has_focus(), true)
			editor._select_metadata(editor.chapter_order_select, "chapter_3_story")
			editor._refresh_chapter_order_actions()
			_expect("last chapter can move earlier", editor.chapter_earlier_button.disabled, false)
			_expect("last chapter cannot move later", editor.chapter_later_button.disabled, true)
			editor._move_chapter(-1)
			var moved_pairs: Array[Dictionary] = editor._chapter_pairs()
			_expect("whole chapter move keeps three pairs", moved_pairs.size(), 3)
			if moved_pairs.size() == 3:
				_expect("first chapter stays first", str(moved_pairs[0].story.id), "first_steps")
				_expect("third chapter moves before second", str(moved_pairs[1].story.id), "chapter_3_story")
				_expect("second chapter follows moved chapter", str(moved_pairs[2].story.id), "chapter_2_story")
			_expect("chapter move enables explicit save", editor.save_button.disabled, false)
			editor._undo()
			var restored_pairs: Array[Dictionary] = editor._chapter_pairs()
			if restored_pairs.size() == 3:
				_expect("whole chapter move is one undo", str(restored_pairs[1].story.id), "chapter_2_story")
			editor._redo()
			_expect("whole chapter move is redoable", str(editor._chapter_pairs()[1].story.id), "chapter_3_story")
			editor._close_chapter_order()
			_expect("closing chapter order returns to its one outline action", editor.chapter_order_button.has_focus(), true)

			var authored_later_battle: Dictionary = editor._campaign_node(
				"chapter_3_battle"
			)
			var direct_preview: Dictionary = editor._battle_preview_source(
				"chapter_3_battle"
			)
			_expect("later battle produces a direct preview package", direct_preview.ok, true)
			if direct_preview.ok:
				var preview_project := _parse(str(direct_preview.source))
				var preview_campaign: Dictionary = preview_project.campaigns[0]
				_expect(
					"direct preview enters the selected later battle",
					str(preview_campaign.flow.entryNodeId),
					"chapter_3_battle"
				)
				var preview_battle := _node_by_id(
					preview_campaign.flow.nodes, "chapter_3_battle"
				)
				_expect(
					"direct preview keeps the authored map",
					str(preview_battle.get("mapId", "")),
					str(authored_later_battle.get("mapId", ""))
				)
				_expect(
					"direct preview keeps every authored placement",
					preview_battle.get("placements", []),
					authored_later_battle.get("placements", [])
				)
				_expect(
					"direct preview keeps the authored objectives",
					preview_battle.get("objectiveIds", []),
					authored_later_battle.get("objectiveIds", [])
				)
				_expect(
					"direct preview keeps the authored battle moments",
					preview_battle.get("moments", []),
					authored_later_battle.get("moments", [])
				)
				_expect(
					"later recruits become available only in the disposable preview",
					preview_campaign.roster[1].has("joinNodeId"),
					false
				)
				_expect(
					"saved campaign still keeps the recruit's authored join point",
					editor.project.campaigns[0].roster[1].joinNodeId,
					"chapter_2_story"
				)
				_expect(
					"direct preview stops after the selected battle",
					str(preview_battle.transitions[0].targetNodeId),
					str(direct_preview.terminal_id)
				)
				_expect(
					"direct later-battle source compiles",
					editor.compiler.compile_source_json(str(direct_preview.source)).ok,
					true
				)

			editor._play_battle("chapter_3_battle", 2)
			for frame in 180:
				await process_frame
				if (
					current_scene.name == "PC"
					and not current_scene.snapshot.is_empty()
				):
					break
			_expect("direct battle opens in the player", current_scene.name, "PC")
			if current_scene.name == "PC":
				_expect("player names the selected later battle", current_scene.current_stage_name, "Chapter Three Battle")
				_expect("direct battle uses requested co-op policy", current_scene.player_count, 2)
				_expect(
					"co-op variant includes its extra authored opponent",
					current_scene.snapshot.get("units", []).size(),
					5
				)
				_expect("direct test cannot write campaign saves", current_scene.campaign_save_root, "")
				_expect(
					"session menu names its editor return",
					current_scene.session_menu_projects.text,
					"VOLTAR AO EDITOR DA CAMPANHA" # The fixture selects pt-BR above.
				)
				current_scene._open_projects()
				await process_frame
				await process_frame
				_expect("direct test returns to campaign outline", current_scene.name, "CampaignEditor")
				if current_scene.name == "CampaignEditor":
					editor = current_scene
					_expect("returned outline keeps its project", editor.project_id, created.id)

	editor.source = post_flow_source
	editor._read_source()
	editor.dirty = editor.source != editor.saved_source
	editor._collect_route()
	editor._refresh_route()
	editor._update_actions()

	creator_context.choose_map("first_crossing", "first_battle")
	creator_context.choose_dialogue("first_steps_dialogue")
	_expect("campaign choice records exact map", creator_context.map_id, "first_crossing")
	_expect(
		"campaign choice records exact battle",
		creator_context.encounter_id,
		"first_battle"
	)
	_expect(
		"campaign choice records exact dialogue",
		creator_context.dialogue_id,
		"first_steps_dialogue"
	)
	creator_context.request_map_action("add_chapter")
	_expect("one-shot map action is returned", creator_context.take_map_action(), "add_chapter")
	_expect("one-shot map action is consumed", creator_context.take_map_action(), "")
	editor._add_next_chapter()
	await process_frame
	await process_frame
	await process_frame
	var map_editor = current_scene
	_expect(
		"add chapter opens the source battle's map",
		str(map_editor._current_map().id),
		"first_crossing"
	)
	_expect(
		"add chapter opens the source battle",
		str(map_editor._current_encounter().node.id),
		"first_battle"
	)
	_expect("add chapter opens its focused dialog", map_editor.chapter_layer.visible, true)
	_expect("add chapter dialog receives controller focus", map_editor.chapter_title.has_focus(), true)

	await _exercise_review_player_assignment(library, creator_context, packed, template, 2)
	await _exercise_review_player_assignment(library, creator_context, packed, template, 1)
	await _exercise_review_solo_opponent(library, creator_context, packed, template)
	localization.call("select_language", prior_language, false)
	for child in root.get_children():
		if child is Control: child.queue_free()
	if failures == 0:
		print("campaign outline smoke passed")
	root.get_node("PCAudio").request_quit(1 if failures > 0 else 0)


func _exercise_review_player_assignment(
	library: ProjectLibrary, context: Node, packed: PackedScene, template: String, player: int
) -> void:
	var project := _parse(template)
	var placements: Array = project.campaigns[0].flow.nodes[1].placements
	if player == 2:
		placements[1].erase("player")
	else:
		placements[0].player = 2
	var created := library.create_project("Review Opening Roster", JSON.stringify(library._integer_numbers(project)))
	_expect("review fixture can be saved as an editable draft", created.ok, true)
	if not created.ok:
		return
	current_scene.queue_free()
	context.open_project(created.id)
	var outline := packed.instantiate() as Control
	root.add_child(outline)
	current_scene = outline
	await process_frame
	_expect("the missing Player %d assignment still compiles" % player,
		outline.compiler.compile_source_json(outline.source).ok, true)
	var readiness := CampaignReadiness.playable_export(outline.project, "first_adventure")
	var seat := "one" if player == 1 else "two"
	_expect("export blocks the missing Player %d assignment" % player, readiness.code, "player_%s_ownership_missing" % seat)
	var solo: Dictionary = outline.campaign.duplicate(true)
	solo.playerMode = "one"
	_expect("the same lineup is ready when 2P is unavailable", CampaignReadiness.opening_issues(solo).is_empty(), true)
	var source_before: String = library.load_source(created.id).source
	outline.review_button.pressed.emit()
	await process_frame
	var guidance: String = outline._t("campaign.players.assign_" + seat, {"battles": "Hold the Crossing"})
	var ownership_help: String = outline._t("map.ownership.choose_player_" + seat)
	var fix := _review_action(outline.review_rows, guidance, outline._t("first_battle.assign_player_" + seat))
	_expect("campaign review names the battle and offers the Player %d action" % player, fix != null, true)
	_expect("checking the opening lineup preserves the source", library.load_source(created.id).source, source_before)
	if fix == null:
		return
	fix.pressed.emit()
	for frame in 5:
		await process_frame
	_expect("review opens the map editor", current_scene.scene_file_path, "res://map_editor.tscn")
	if current_scene.scene_file_path != "res://map_editor.tscn":
		return
	var map_editor := current_scene as Control
	_expect("review targets the affected battle", context.encounter_id, "first_battle")
	_expect("review opens the ownership tool", map_editor.active_tool, "ownership")
	_expect("review opens the 2P formation", map_editor.preview_players, 2)
	_expect("ownership guidance names the intended seat", map_editor.status_label.text, ownership_help)
	_expect("opening ownership leaves the saved roster untouched", library.load_source(created.id).source, source_before)
	map_editor._paint_cell(4 * int(map_editor._current_map().width) + 1)
	_expect("assigning an ally to the missing seat restores export readiness",
		CampaignReadiness.playable_export(map_editor.project, "first_adventure").ok, true)
	_expect("the corrected lineup saves", map_editor._save(), true)
	map_editor._request_projects()
	for frame in 5:
		await process_frame
	_expect("the corrected lineup returns to the outline", current_scene.scene_file_path, "res://campaign_editor.tscn")
	if current_scene.scene_file_path == "res://campaign_editor.tscn":
		current_scene.review_button.pressed.emit()
		await process_frame
		_expect("reopened review clears the repaired opening warning", _tree_has_text(current_scene.review_rows, guidance), false)


func _exercise_review_solo_opponent(
	library: ProjectLibrary, context: Node, packed: PackedScene, template: String
) -> void:
	var project := _parse(template)
	for placement: Dictionary in project.campaigns[0].flow.nodes[1].placements:
		if placement.side == "second":
			placement.minimumPlayers = 2
	var created := library.create_project("Review Solo Opponent", JSON.stringify(library._integer_numbers(project)))
	_expect("the solo opponent fixture opens as an editable draft", created.ok, true)
	if not created.ok:
		return
	current_scene.queue_free()
	context.open_project(created.id)
	context.map_preview_players = 2
	var outline := packed.instantiate() as Control
	root.add_child(outline)
	current_scene = outline
	await process_frame
	var source_before: String = library.load_source(created.id).source
	var guidance: String = outline._t("campaign.review.place_opponent", {"battles": "Hold the Crossing", "players": 1})
	outline.review_button.pressed.emit()
	await process_frame
	var fix := _review_action(outline.review_rows, guidance, outline._t("first_battle.place_sides"))
	_expect("review offers placement for the missing solo opponent", fix != null, true)
	if fix == null:
		return
	fix.pressed.emit()
	for frame in 5:
		await process_frame
	var map_editor := current_scene as Control
	_expect("opponent placement opens the affected map", map_editor.scene_file_path, "res://map_editor.tscn")
	if map_editor.scene_file_path != "res://map_editor.tscn":
		return
	_expect("the solo warning opens the 1P formation after a 2P preview", map_editor.preview_players, 1)
	_expect("review opens the enemy placement picker", map_editor.placement_layer.visible and map_editor.placement_kind == "enemy", true)
	_expect("opening the picker preserves the source", library.load_source(created.id).source, source_before)
	map_editor.placement_apply_button.pressed.emit()
	map_editor._paint_cell(2 * int(map_editor._current_map().width) + 3)
	_expect("placing the enemy makes the campaign eligible for export",
		CampaignReadiness.playable_export(map_editor.project, "first_adventure").ok, true)


func _review_action(rows: Control, message: String, label: String) -> Button:
	for row: Node in rows.get_children():
		if row.get_child_count() == 2 and row.get_child(0).text == message and row.get_child(1).text == label:
			return row.get_child(1) as Button
	return null


func _exercise_unused_battle_delete(editor: Control) -> void:
	var original_source: String = editor.source
	var original_dirty: bool = editor.dirty
	var original_campaign_id := str(editor.campaign.get("id", ""))
	var original_undo: Array[String] = editor.undo_stack.duplicate()
	var original_redo: Array[String] = editor.redo_stack.duplicate()
	var fixture := _parse(original_source)
	var first_campaign: Dictionary = fixture.campaigns[0].duplicate(true)
	var selected_index := -1
	for index in fixture.campaigns.size():
		if str(fixture.campaigns[index].get("id", "")) == original_campaign_id:
			selected_index = index
			break
	_expect("unused battle fixture finds selected campaign", selected_index >= 0, true)
	if selected_index < 0:
		return
	var selected_campaign: Dictionary = fixture.campaigns[selected_index].duplicate(true)
	var flow: Dictionary = selected_campaign.flow.duplicate(true)
	var nodes: Array = flow.nodes.duplicate(true)
	var unused_battle: Dictionary = nodes[1].duplicate(true)
	unused_battle.id = "unused_skirmish"
	unused_battle.name = "Unused Skirmish"
	nodes.append(unused_battle)
	flow.nodes = nodes
	selected_campaign.flow = flow
	fixture.campaigns[selected_index] = selected_campaign
	editor.source = JSON.stringify(editor._integer_numbers(fixture), "  ", true) + "\n"
	_expect("unused battle fixture compiles", editor.compiler.compile_source_json(editor.source).ok, true)
	editor.campaign = {"id": original_campaign_id}
	editor._read_source()
	editor._collect_route()
	editor._refresh_route()
	var undo_size: int = editor.undo_stack.size()
	editor._open_dependency_review(
		"battle", "unused_skirmish", editor.battle_dependency_buttons.unused_skirmish
	)
	_expect("unused battle review names exact battle", editor.dependency_heading.text.contains("UNUSED SKIRMISH"), true)
	_expect("unused battle review reports no incoming route", editor.dependency_uses.text, "Nenhuma rota ou conteúdo do projeto usa esta batalha.")
	_expect("unused battle can reach explicit confirmation", editor.dependency_confirm_button.disabled, false)
	_expect("unused battle deletion succeeds", editor._confirm_dependency_delete(), true)
	_expect("battle deletion is exactly one undo operation", editor.undo_stack.size(), undo_size + 1)
	var deleted := _parse(editor.source)
	_expect("battle deletion preserves exact selected campaign", str(editor.campaign.id), original_campaign_id)
	_expect("battle deletion preserves the other campaign", deleted.campaigns[0], first_campaign)
	_expect("battle deletion removes only named node", _node_by_id(deleted.campaigns[selected_index].flow.nodes, "unused_skirmish").is_empty(), true)
	_expect("battle deletion candidate compiles", editor.compiler.compile_source_json(editor.source).ok, true)
	editor._undo()
	_expect("battle delete undo restores named node", _node_by_id(_parse(editor.source).campaigns[selected_index].flow.nodes, "unused_skirmish").is_empty(), false)
	_expect("battle delete undo preserves campaign identity", str(editor.campaign.id), original_campaign_id)
	editor._redo()
	_expect("battle delete redo removes named node", _node_by_id(_parse(editor.source).campaigns[selected_index].flow.nodes, "unused_skirmish").is_empty(), true)
	_expect("battle delete redo preserves campaign identity", str(editor.campaign.id), original_campaign_id)
	editor.source = original_source
	editor.dirty = original_dirty
	editor.undo_stack = original_undo
	editor.redo_stack = original_redo
	editor.campaign = {"id": original_campaign_id}
	editor._read_source()
	editor._collect_route()
	editor._refresh_route()
	editor._update_actions()


func _expect(label: String, actual: Variant, expected: Variant) -> void:
	if actual != expected:
		failures += 1
		push_error("%s: expected %s, got %s" % [label, expected, actual])


func _argument_path(prefix: String) -> String:
	for argument: String in OS.get_cmdline_user_args():
		if argument.begins_with(prefix):
			return argument.trim_prefix(prefix)
	return ""


func _node_by_id(nodes: Array, node_id: String) -> Dictionary:
	for node_value: Variant in nodes:
		if node_value is Dictionary and str(node_value.get("id", "")) == node_id:
			return node_value
	return {}


func _tree_has_text(node: Node, expected: String) -> bool:
	if node is Label and node.text == expected:
		return true
	if node is BaseButton and node.text == expected:
		return true
	for child: Node in node.get_children():
		if _tree_has_text(child, expected):
			return true
	return false


func _parse(value: String) -> Dictionary:
	var parsed: Variant = JSON.parse_string(value)
	return parsed if parsed is Dictionary else {}

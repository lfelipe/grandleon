# SPDX-License-Identifier: MIT
class_name CampaignReadiness
extends RefCounted


static func playable_export(project: Dictionary, campaign_id := "") -> Dictionary:
	var campaigns_value: Variant = project.get("campaigns", [])
	if not campaigns_value is Array or campaigns_value.is_empty():
		return {"ok": true}
	var campaign_value: Variant = null
	if not campaign_id.is_empty():
		for value: Variant in campaigns_value:
			if value is Dictionary and str(value.get("id", "")) == campaign_id:
				campaign_value = value
				break
	elif campaigns_value.size() == 1:
		campaign_value = campaigns_value[0]
	else:
		return {
			"ok": false,
			"code": "campaign_selection_required",
			"message": "Choose which campaign this player build should start.",
		}
	if campaign_value == null:
		return {
			"ok": false,
			"code": "campaign_not_found",
			"message": "The selected campaign is no longer available.",
		}
	if not campaign_value is Dictionary:
		return {"ok": true}
	var mode := str(campaign_value.get("playerMode", "one"))
	var issues := opening_issues(campaign_value)
	if not issues.is_empty():
		var issue := issues[0]
		var gaps := _battle_names(issue.battles)
		return {"ok": false, "code": issue.code, "mode": mode, "gaps": gaps,
			"message": "%s Missing: %s." % [issue.message, ", ".join(gaps)]}
	return {"ok": true, "mode": mode, "gaps": []}


static func opening_issues(campaign: Dictionary) -> Array[Dictionary]:
	var issues: Array[Dictionary] = []
	var mode := str(campaign.get("playerMode", "one"))
	for requirement: Array in [
		[1, "player_one", "solo_army_missing", "campaign.players.assign_solo",
			"Place an allied character at the start of every 1p battle."],
		[2, "player_one", "player_one_ownership_missing", "campaign.players.assign_one",
			"Assign Player 1 an opening allied character in every 2p battle."],
		[2, "player_two", "player_two_ownership_missing", "campaign.players.assign_two",
			"Assign Player 2 an opening allied character in every 2p battle."],
		[1, "opponents", "missing_opening_opponent", "campaign.review.place_opponent",
			"Place at least one enemy on the board at the start of every 1p battle."],
		[2, "opponents", "missing_opening_opponent", "campaign.review.place_opponent",
			"Place at least one enemy on the board at the start of every 2p battle."],
	]:
		if not allows_mode(mode, requirement[0]): continue
		var battles := _opening_battles(campaign, requirement[0], requirement[1])
		if not battles.is_empty():
			issues.append({"players": requirement[0], "code": requirement[2],
				"label": requirement[3], "message": requirement[4], "battles": battles})
	return issues


static func allows_mode(mode: String, players: int) -> bool:
	return (players == 1 and mode != "two") or (players == 2 and mode != "one")


static func route_graph(campaign: Dictionary) -> Dictionary:
	var nodes := {}
	var reached := {}
	var flow: Variant = campaign.get("flow")
	if not flow is Dictionary:
		return {"nodes": nodes, "reached": reached}
	for value: Variant in _source_array(flow, "nodes"):
		if value is Dictionary and value.get("id") is String:
			nodes[value.id] = value
	var pending: Array = [flow.get("entryNodeId", "")]
	while not pending.is_empty():
		var id: Variant = pending.pop_back()
		if not id is String or reached.has(id) or not nodes.has(id):
			continue
		reached[id] = nodes[id]
		for edge: Variant in _source_array(nodes[id], "transitions"):
			if edge is Dictionary:
				pending.append(edge.get("targetNodeId", ""))
	return {"nodes": nodes, "reached": reached}


static func release_warnings(project: Dictionary, campaign: Dictionary, has_custom_assets := false) -> Array[Dictionary]:
	var warnings: Array[Dictionary] = []
	if bool(project.get("invulnerableForTesting", false)):
		warnings.append({
			"code": "invulnerable_for_testing",
			"screen": "settings",
			"message": "Testing invulnerability is turned on in Game Settings. Turn it off before sharing a finished game.",
		})
	if has_custom_assets:
		warnings.append({
			"code": "unsupported_player_assets",
			"screen": "export",
			"message": "Project contains files in assets/. Playable, PC, and Console exports require built-in artwork and sound.",
		})
	if not campaign.is_empty():
		var graph := route_graph(campaign)
		var reached: Dictionary = graph.reached
		var has_terminal := false
		for id: String in reached:
			var node: Dictionary = reached[id]
			if str(node.get("kind", "")) == "terminal":
				has_terminal = true
				break
		if not reached.is_empty() and not has_terminal:
			warnings.append({
				"code": "no_reachable_ending",
				"screen": "campaign",
				"message": "No ending can be reached from this campaign's starting step. Connect a battle or story outcome to an ending.",
			})
	return warnings


static func playstation_diagnostics(compiler: RefCounted, source: String, project: Dictionary, campaign_id: String) -> Array[Dictionary]:
	var issues: Array[Dictionary] = []
	if compiler == null or not compiler.has_method("target_budget_report"):
		return issues
	var report: Dictionary = compiler.target_budget_report(source)
	if not bool(report.get("ok", false)):
		return issues
	var psx: Variant = report.get("playstation", {})
	if not psx is Dictionary:
		return issues
	if bool(psx.get("exceeded", false)):
		var summary := str(psx.get("summary", "PlayStation hardware limits exceeded."))
		issues.append({
			"ok": false,
			"code": "playstation_budget_limit",
			"campaign_id": campaign_id,
			"message": "PlayStation limit: %s" % summary,
		})
	return issues


static func nintendo64_limits(project: Dictionary, campaign_id: String) -> Dictionary:
	var issues := nintendo64_diagnostics(project, campaign_id)
	return {"ok": true} if issues.is_empty() else issues[0]


static func nintendo64_diagnostics(project: Dictionary, campaign_id: String) -> Array[Dictionary]:
	var issues: Array[Dictionary] = []
	var limits: Variant = JSON.parse_string(FileAccess.get_file_as_string(
		"res://content/nintendo64_limits.json"
	))
	if not limits is Dictionary:
		return issues
	var maps := {}
	for value: Variant in _source_array(project, "maps"):
		if value is Dictionary and value.get("id") is String:
			maps[value.id] = value
	for campaign: Variant in _source_array(project, "campaigns"):
		if not campaign is Dictionary or campaign.get("id", "") != campaign_id:
			continue
		if not campaign.get("flow") is Dictionary:
			break
		var reached: Dictionary = route_graph(campaign).reached
		for id: String in reached:
			var node: Dictionary = reached[id]
			if node.get("kind", "") != "encounter" or not maps.has(node.get("mapId", "")):
				continue
			var map: Dictionary = maps[node.mapId]
			if typeof(map.get("width")) not in [TYPE_INT, TYPE_FLOAT] or typeof(map.get("height")) not in [TYPE_INT, TYPE_FLOAT]:
				continue
			var width := int(map.get("width", 0))
			var height := int(map.get("height", 0))
			var cells := width * height
			var stage := str(node.get("name", node.get("id", "")))
			var map_name := str(map.get("name", node.mapId))
			if cells > int(limits.mapCells):
				issues.append({"ok": false, "code": "nintendo64_map_cell_limit",
					"campaign_id": campaign_id, "node_id": id, "map_id": node.mapId,
					"message": "%s uses %s (%d × %d, %d cells). Nintendo 64 supports %d cells. Reduce the map size." %
						[stage, map_name, width, height, cells, int(limits.mapCells)]})
			var surroundings: Variant = map.get("surroundings")
			if surroundings is Dictionary and surroundings.get("mode") in ["continue", "automatic", "manual", "fill", "blend"]:
				if typeof(surroundings.get("depth")) not in [TYPE_INT, TYPE_FLOAT]:
					continue
				var depth := int(surroundings.get("depth", 0))
				var exterior := (width + 2 * depth) * (height + 2 * depth) - cells
				if exterior > int(limits.exteriorCells):
					issues.append({"ok": false, "code": "nintendo64_exterior_cell_limit",
						"campaign_id": campaign_id, "node_id": id, "map_id": node.mapId,
						"message": "%s uses %s with %d exterior cells at depth %d. Nintendo 64 supports %d. Reduce surroundings depth." %
							[stage, map_name, exterior, depth, int(limits.exteriorCells)]})
		issues.append_array(_nintendo64_drawing_diagnostics(project, campaign, reached, limits))
		break
	return issues


static func _source_array(source: Dictionary, key: String) -> Array:
	var value: Variant = source.get(key)
	return value if value is Array else []


static func _nintendo64_drawing_diagnostics(
	project: Dictionary, campaign: Dictionary, reached: Dictionary, limits: Dictionary
) -> Array[Dictionary]:
	var issues: Array[Dictionary] = []
	var art := _console_character_drawings(project)
	var count: int = art.bank.size()
	if count > int(limits.characterDrawings):
		issues.append({"ok": false, "code": "nintendo64_character_drawing_limit",
			"message": "The project needs %d character drawings. Nintendo 64 cartridges support %d. Reuse a style, figure, archetype and faction colour across more units." %
				[count, int(limits.characterDrawings)]})
	if count <= int(limits.battleCharacterDrawings):
		return issues
	var solo: bool = campaign.get("playerMode", "one") == "one"
	for id: String in reached:
		var node: Dictionary = reached[id]
		if node.get("kind", "") != "encounter":
			continue
		var drawings := {}
		for placement: Variant in _source_array(node, "placements"):
			if not placement is Dictionary or (solo and placement.get("minimumPlayers", 1) == 2):
				continue
			var choices: Array = art.units.get(placement.get("unitTypeId"), [])
			if not choices.is_empty():
				drawings[choices.back() if placement.get("side") == "second" else choices.front()] = true
		if drawings.size() > int(limits.battleCharacterDrawings):
			issues.append({"ok": false, "code": "nintendo64_battle_character_drawing_limit",
				"campaign_id": str(campaign.get("id", "")), "node_id": id, "map_id": str(node.get("mapId", "")),
				"message": "%s needs %d character drawings. Nintendo 64 supports %d per battle. Reuse a style, figure, archetype and faction colour in this battle." %
					[str(node.get("name", id)), drawings.size(), int(limits.battleCharacterDrawings)]})
	return issues


static func _console_character_drawings(project: Dictionary) -> Dictionary:
	# The console art bank covers every unit type in the project. Match its
	# colour fallbacks and legacy archetype search (generate-character-art.py).
	var factions := {}
	var palette := GrandleonArtLibrary.COLOUR_NAMES
	var authored_factions := _source_array(project, "factions")
	for index in authored_factions.size():
		var faction: Variant = authored_factions[index]
		if faction is Dictionary and faction.get("id") is String and not faction.id.is_empty():
			var colour := str(faction.get("color", ""))
			factions[faction.id] = colour if not colour.is_empty() else palette[index % palette.size()]
	var classes := {}
	for role: Variant in _source_array(project, "classes"):
		if role is Dictionary and role.get("id") is String and not role.id.is_empty():
			var label := str(role.get("name", ""))
			classes[role.id] = label if not label.is_empty() else str(role.id)

	var drawings := {}
	var units := {}
	for unit: Variant in _source_array(project, "unitTypes"):
		if not unit is Dictionary:
			continue
		var style := str(unit.get("characterStyleId", ""))
		if style.is_empty():
			style = str(project.get("characterStyleId", ""))
		var figure := str(unit.get("characterFigureId", ""))
		if figure.is_empty():
			figure = str(project.get("characterFigureId", ""))
		var archetype := str(unit.get("characterArchetypeId", ""))
		if not unit.has("characterArchetypeId"):
			archetype = _legacy_console_archetype(
				str(classes.get(unit.get("classId", ""), "")), str(unit.get("name", ""))
			)
		var choices: Array = []
		for colour: String in [factions[unit.factionId]] if factions.has(unit.get("factionId")) else ["blue", "red"]:
			var drawing := [
				style if not style.is_empty() else "medieval",
				figure if not figure.is_empty() else "first",
				archetype, colour,
			]
			drawings[drawing] = true
			choices.append(drawing)
		if unit.get("id") is String:
			units[unit.id] = choices
	return {"bank": drawings, "units": units}


static func _legacy_console_archetype(role: String, unit: String) -> String:
	for label: String in [role.to_lower(), unit.to_lower()]:
		for archetype: String in GrandleonArtLibrary.ARCHETYPE_NAMES:
			if label.contains(archetype):
				return archetype
	return "knight"


static func opening_sides(battle: Dictionary, players: int) -> Dictionary:
	var counts := {"player_one": 0, "player_two": 0, "opponents": 0}
	var gated := {}
	for area: Variant in battle.get("entryAreas", []):
		if area is Dictionary:
			for identity: Variant in area.get("wavePlacementIds", []): gated[identity] = true
	for value: Variant in battle.get("placements", []):
		if not value is Dictionary or int(value.get("minimumPlayers", 1)) > players or value.has("arrival") or gated.has(value.get("id")):
			continue
		if str(value.get("side", "second")) != "first":
			counts.opponents += 1
		elif players == 2 and int(value.get("player", 1)) == 2:
			counts.player_two += 1
		else:
			counts.player_one += 1
	return counts


static func can_test_battle(battle: Dictionary, players: int) -> bool:
	var counts := opening_sides(battle, players)
	return counts.opponents > 0 and counts.player_one > 0 and (players == 1 or counts.player_two > 0)


static func allows_draft_opening(result: Dictionary) -> bool:
	if result.get("ok", false): return true
	var diagnostics: Array = result.get("diagnostics", [])
	return not diagnostics.is_empty() and diagnostics.all(
		func(diagnostic: Dictionary) -> bool:
			return diagnostic.get("code", "") in ["missing_opening_ally", "missing_opening_opponent"]
	)


static func _opening_battles(campaign: Dictionary, players: int, key: String) -> Array[Dictionary]:
	var battles: Array[Dictionary] = []
	var flow_value: Variant = campaign.get("flow", {})
	if not flow_value is Dictionary: return battles
	for node: Variant in flow_value.get("nodes", []):
		if not node is Dictionary or str(node.get("kind", "")) != "encounter": continue
		if opening_sides(node, players)[key] == 0:
			battles.append(node)
	return battles


static func _battle_names(battles: Array[Dictionary]) -> Array[String]:
	var names: Array[String] = []
	for battle: Dictionary in battles:
		names.append(str(battle.get("name", battle.get("id", "unnamed battle"))))
	return names


static func guidance(campaign: Dictionary, players: int, translate: Callable) -> String:
	var first := _battle_names(_opening_battles(campaign, players, "player_one"))
	var notes: Array[String] = []
	if not first.is_empty():
		var key := "campaign.players.assign_solo" if players == 1 else "campaign.players.assign_one"
		notes.append(translate.call(key, {"battles": ", ".join(first)}))
	if players == 2:
		var second := _battle_names(_opening_battles(campaign, players, "player_two"))
		if not second.is_empty():
			notes.append(translate.call("campaign.players.assign_two", {"battles": ", ".join(second)}))
	var opponents := _battle_names(_opening_battles(campaign, players, "opponents"))
	if not opponents.is_empty():
		notes.append(translate.call("campaign.players.place_opponent", {"battles": ", ".join(opponents)}))
	return "\n".join(notes)

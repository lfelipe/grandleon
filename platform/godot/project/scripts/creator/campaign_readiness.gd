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
	var campaign: Dictionary = campaign_value
	var mode := str(campaign.get("playerMode", "one"))
	for requirement: Array in [
		[1, 1, "solo_army_missing", "Place an allied character at the start of every 1p battle."],
		[2, 1, "player_one_ownership_missing", "Assign Player 1 an opening allied character in every 2p battle."],
		[2, 2, "player_two_ownership_missing", "Assign Player 2 an opening allied character in every 2p battle."],
	]:
		if not allows_mode(mode, requirement[0]): continue
		var gaps := ownership_gaps(campaign, requirement[0], requirement[1])
		if not gaps.is_empty():
			return {"ok": false, "code": requirement[2], "mode": mode, "gaps": gaps,
				"message": "%s Missing: %s." % [requirement[3], ", ".join(gaps)]}
	return {"ok": true, "mode": mode, "gaps": []}


static func allows_mode(mode: String, players: int) -> bool:
	return (players == 1 and mode != "two") or (players == 2 and mode != "one")


static func opening_sides(battle: Dictionary, players: int) -> Dictionary:
	var counts := {"player_one": 0, "player_two": 0, "opponents": 0}
	for value: Variant in battle.get("placements", []):
		if not value is Dictionary or int(value.get("minimumPlayers", 1)) > players or value.has("arrival"):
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
	return counts.player_one > 0 and (players == 1 or counts.player_two > 0)


static func ownership_gaps(campaign: Dictionary, players: int, owner: int) -> Array[String]:
	var gaps: Array[String] = []
	var flow_value: Variant = campaign.get("flow", {})
	if not flow_value is Dictionary: return gaps
	var key := "player_one" if owner == 1 else "player_two"
	for node: Variant in flow_value.get("nodes", []):
		if not node is Dictionary or str(node.get("kind", "")) != "encounter": continue
		if opening_sides(node, players)[key] == 0:
			gaps.append(str(node.get("name", node.get("id", "unnamed battle"))))
	return gaps


static func guidance(campaign: Dictionary, players: int, translate: Callable) -> String:
	var first := ownership_gaps(campaign, players, 1)
	var notes: Array[String] = []
	if not first.is_empty():
		var key := "campaign.players.assign_solo" if players == 1 else "campaign.players.assign_one"
		notes.append(translate.call(key, {"battles": ", ".join(first)}))
	if players == 2:
		var second := ownership_gaps(campaign, players, 2)
		if not second.is_empty():
			notes.append(translate.call("campaign.players.assign_two", {"battles": ", ".join(second)}))
	return "\n".join(notes)

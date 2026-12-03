# SPDX-License-Identifier: MIT
extends SceneTree

const LaunchContextScript = preload("res://scripts/launch_context.gd")

var failures := 0


func _init() -> void:
	call_deferred("_run")


func _run() -> void:
	var source := FileAccess.get_file_as_string("res://content/included_games.json")
	var parsed := JSON.new()
	_expect("included-game manifest parses", parsed.parse(source), OK)
	var games: Array = parsed.data.get("games", []) if parsed.data is Dictionary else []
	_expect("manifest has one unified demo", games.size(), 1)
	if games.size() == 1:
		_expect("demo is Steel and Cedar", games[0].campaign, "steel_and_cedar")
		_expect("demo lets players choose", str(games[0].playerMode), "choice")
		_expect("compiled demo exists", FileAccess.file_exists(str(games[0].path)), true)
		_check_home_caption()
		await process_frame

	var context = LaunchContextScript.new()
	context.stage_package(
		PackedByteArray([1, 2, 3]), "tarnholt_line", true, 1,
		"res://campaign_editor.tscn", "Cedar Watch", "pt-BR"
	)
	var staged: Dictionary = context.take_package()
	_expect("staged campaign retained", staged.campaign, "tarnholt_line")
	_expect("staged one-player count retained", int(staged.players), 1)
	_expect("staged package retained", staged.package, PackedByteArray([1, 2, 3]))
	_expect("staged editor return retained", staged.preview_return_scene, "res://campaign_editor.tscn")
	_expect("staged battle label retained", staged.preview_label, "Cedar Watch")
	_expect("staged authored language retained", staged.language, "pt-BR")
	_expect("taking a package clears it", context.take_package().is_empty(), true)
	context.stage_package(PackedByteArray([4]), "emberbound", false, 99)
	var ordinary: Dictionary = context.take_package()
	_expect("staged count is bounded", int(ordinary.players), 2)
	_expect("ordinary launch has no editor return", ordinary.preview_return_scene, "")
	_expect("ordinary launch leaves game language for the player", ordinary.language, "")
	context.free()

	if failures == 0:
		print("included campaign manifest smoke passed")
	quit(1 if failures > 0 else 0)


func _check_home_caption() -> void:
	var localization := root.get_node("Localization")
	var previous: String = localization.current_language()
	var home = load("res://home.tscn").instantiate()
	home.creator_enabled = false
	root.add_child(home)
	var captions := {
		"en": "ONE OR TWO-PLAYER INCLUDED CAMPAIGN",
		"es": "CAMPAÑA INCLUIDA PARA UNO O DOS JUGADORES",
		"pt-BR": "CAMPANHA INCLUÍDA PARA UM OU DOIS JOGADORES",
	}
	for locale: String in captions:
		localization.select_language(locale, false)
		home._rebuild_localized_interface()
		var text := ""
		for button: Node in home.games_list.get_children():
			if button is Button and button.get_meta("game_focus", []) == [
				"included", "res://content/included/steel_and_cedar.gpk", "steel_and_cedar"
			]:
				text = button.text
				break
		_expect("included campaign caption in " + locale, text, "STEEL AND CEDAR\n" + captions[locale])
	home.free()
	localization.select_language(previous, false)


func _expect(label: String, actual: Variant, expected: Variant) -> void:
	if actual != expected:
		failures += 1
		push_error("%s: expected %s, got %s" % [label, expected, actual])

# SPDX-License-Identifier: MIT
extends SceneTree

const BackdropPackResolver = preload("res://scripts/conversation_backdrop_resolver.gd")
const ConversationBackdrop = preload("res://scripts/conversation_backdrop.gd")

var failures := 0


func _init() -> void:
	call_deferred("_run")


func _run() -> void:
	var resolver = BackdropPackResolver.new()
	var authored_names := [
		"", "throne_hall", "night_camp", "deep_wood", "mountain_dusk",
		"open_sea", "star_field", "crypt",
		"tavern_hearth", "village_square", "war_tent",
		"ancient_ruins", "desert_bazaar", "command_bridge",
	]
	for index: int in authored_names.size():
		_expect("built-in backdrop index %d" % index,
			resolver.authored_backdrop_id(index), authored_names[index])
	_expect("invalid backdrop index falls back", resolver.authored_backdrop_id(authored_names.size()), "")
	var snapshot := {
		"width": 6,
		"height": 4,
		"units": [{
			"id": 10, "unit_type_id": 101, "x": 2, "y": 2,
			"health": 12, "on_board": true,
		}],
	}
	var terrain: Array = [
		2, 2, 9, 12, 12, 2,
		2, 9, 9, 12, 12, 2,
		2, 9, 9, 12, 9, 2,
		2, 2, 9, 12, 2, 2,
	]
	var first: Dictionary = resolver.resolve_for_conversation(
		"forest_parley", 0, true, snapshot, terrain, [101]
	)
	var repeated: Dictionary = resolver.resolve_for_conversation(
		"forest_parley", 0, true, snapshot, terrain, [101]
	)
	_expect("on-map dialogue uses terrain layers", first.mode, "layers")
	_expect("on-map dialogue records its source", first.source, "terrain")
	_expect("cast identity anchors the composition", first.anchor, Vector2i(2, 2))
	_expect("terrain composition selects the forest pack", first.pack_id, "medieval_forest_gate")
	_expect("the reviewed forest panorama owns its complete floor", float(first.floor_strip_top), 1.0)
	_expect("the paved transition is part of local context", int(first.transition_mask) != 0, true)
	_expect("one scene keeps one deterministic selection", repeated, first)
	_expect("the variant follows the manifest seed rule", int(first.variant), int(first.seed) % 3)
	_expect("terrain composition has multiple depth layers", first.layer_paths.size() >= 3, true)
	var subject_snapshot: Dictionary = snapshot.duplicate(true)
	subject_snapshot.units.append({
		"id": 20, "unit_type_id": 101, "x": 1, "y": 1,
		"health": 0, "on_board": false,
	})
	var subject: Dictionary = resolver.resolve_for_conversation(
		"fallen_envoy", 0, true, subject_snapshot, terrain, [101], 20
	)
	_expect("a triggered moment anchors its exact placement", subject.anchor, Vector2i(1, 1))

	var authored: Dictionary = resolver.resolve_for_conversation(
		"camp_memory", 3, false
	)
	_expect("authored Deep Wood resolves between maps", authored.mode, "layers")
	_expect("off-map composition records authored source", authored.source, "authored")
	_expect("portable backdrop index keeps its identity", authored.authored_backdrop, "deep_wood")
	_expect("authored composition uses every pool layer", authored.layer_paths.size(), 4)
	_expect("authored Deep Wood keeps the reviewed source floor", float(authored.floor_strip_top), 1.0)
	var camp: Dictionary = resolver.resolve_for_conversation("watch_camp", 2, false)
	_expect("night camp uses its dedicated painted story plate", camp.mode, "plate")
	_expect("night camp plate path matches manifest", camp.layer_paths, ["res://art/story/night_camp.png"])
	var camp_over_board: Dictionary = resolver.resolve_for_conversation(
		"watch_camp", 2, true, snapshot, terrain, [101]
	)
	_expect("explicit night camp plate takes precedence over a daytime battle", camp_over_board, camp)
	_expect("daytime forest remains ungraded", authored.lighting.is_empty(), true)
	var throne: Dictionary = resolver.resolve_for_conversation("council", 1, false)
	_expect("throne hall resolves its painted story plate", throne.mode, "plate")
	_expect("throne hall plate path matches manifest", throne.layer_paths, ["res://art/story/throne_hall.png"])
	var dusk: Dictionary = resolver.resolve_for_conversation("ridge_march", 4, false)
	_expect("mountain dusk resolves its painted story plate", dusk.mode, "plate")
	_expect("mountain dusk plate path matches manifest", dusk.layer_paths, ["res://art/story/mountain_dusk.png"])
	var sea: Dictionary = resolver.resolve_for_conversation("distant_horizon", 5, false)
	_expect("off-board open sea selects its authored plate", sea.mode, "plate")
	_expect("the sea uses one painted layer", sea.layer_paths.size(), 1)
	var sea_over_board: Dictionary = resolver.resolve_for_conversation(
		"distant_horizon", 5, true, snapshot, terrain, [101]
	)
	_expect("explicit sea art also takes precedence over local terrain", sea_over_board, sea)
	var stars: Dictionary = resolver.resolve_for_conversation(
		"stars", 6, false
	)
	_expect("the authored star field selects its painted plate", stars.mode, "plate")
	_expect("star field plate path matches manifest", stars.layer_paths, ["res://art/story/star_field.png"])
	var crypt: Dictionary = resolver.resolve_for_conversation("crypt", 7, false)
	_expect("crypt selects its painted story plate", crypt.mode, "plate")
	_expect("crypt plate path matches manifest", crypt.layer_paths, ["res://art/story/crypt.png"])
	var empty_resolver = BackdropPackResolver.new({"packs": [], "story_plates": {}})
	var unsupported: Dictionary = empty_resolver.resolve_for_conversation("crypt", 7, false)
	_expect("unsupported authored art fails cleanly", unsupported.mode, "fallback")
	_expect("fallback preserves the authored identity", unsupported.authored_backdrop, "crypt")

	var exchange: Dictionary = resolver.resolve_for_exchange(
		"attack_10_20", snapshot, terrain,
		[Vector2i(1, 2), Vector2i(4, 1)]
	)
	_expect("combat can reuse the production resolver", exchange.mode, "layers")
	_expect("combat focus cells stay in its stable seed", exchange.seed_input.contains("1,2;4,1"), true)
	_verify_steel_and_cedar_routes(resolver, snapshot)

	var view = ConversationBackdrop.new()
	get_root().add_child(view)
	_expect("resolved layers can be presented", view.present(first), true)
	var state: Dictionary = view.presentation_state()
	_expect("every resolved layer is drawn", state.layer_count, first.layer_paths.size())
	_expect("static backdrops leave ambient motion off", state.ambient_motion, false)
	view.set_motion_enabled(true)
	_expect("full motion enables ambient motes without replacing the composition", view.presentation_state().ambient_motion, true)
	view.set_motion_enabled(false)
	_expect("reduced motion immediately hides the motes", view.presentation_state().ambient_motion, false)
	_expect("busy art receives a readability tone", state.has_overview_tone, true)
	_expect("dialogue panel receives a dedicated scrim", state.has_text_safe_scrim, true)
	_expect(
		"portrait and text panel fit inside the safe region",
		Rect2(state.safe_rect).encloses(Rect2(170, 680, 1580, 300)), true
	)
	_expect("repeating a line keeps the live composition", view.present(repeated), true)
	var touch_frame := Rect2(16, 346, 768, 184)
	view.set_reading_frame(touch_frame)
	_expect("a resized dialogue panel moves its text-safe scrim", view._safe_scrim.get_rect(), touch_frame)
	_expect("reusing cached art preserves the resized scrim", view.present(repeated), true)
	_expect("the scrim stays under the touch panel", view._safe_scrim.get_rect(), touch_frame)
	# Use identical layer identities to exercise the fast path across a tone change.
	var graded := repeated.duplicate(true)
	graded.lighting = {
		"ambient": [0.40, 0.54, 0.76],
		"warm": [1.16, 0.78, 0.40],
		"focus": [0.50, 0.65],
		"radius": [0.29, 0.39],
	}
	_expect("a lighting-only change rebuilds the live layers", view.present(graded), true)
	_expect("night lighting is applied to the texture rather than the safe scrim",
		view._layer_nodes[0].material is ShaderMaterial, true)
	view.present(repeated)
	_expect("leaving the night treatment restores daylight", view._layer_nodes[0].material == null, true)
	_expect("the sea plate can be presented", view.present(sea), true)
	var sea_texture: TextureRect = view._layer_nodes.front()
	view.set_motion_enabled(true)
	_expect("painted seas stay still in full motion", view.presentation_state().ambient_motion, false)
	_expect("the sea plate keeps the reading scrim", view._safe_scrim.get_rect(), touch_frame)
	_expect("another line can present the same sea plate", view.present(sea), true)
	_expect("another line retains the sea texture node", view._layer_nodes.front(), sea_texture)
	_expect("the authored star field plate can be presented", view.present(stars), true)
	var procedural_stars: Dictionary = empty_resolver.resolve_for_conversation("stars", 6, false)
	_expect("procedural star field fallback still resolves", procedural_stars.mode, "stars")
	_expect("the authored sky replaces layered art", view.present(procedural_stars), true)
	_expect("the sky keeps the reading scrim", view.presentation_state().has_text_safe_scrim, true)
	_expect("the authored stars display without requiring motion", view.presentation_state().has_starfield, true)
	_expect("the star field reuses its original layer on the next line", view.present(procedural_stars), true)
	_expect("fallback removes stale art", view.present(unsupported), false)
	_expect("fallback leaves no old layers visible", view.presentation_state().visible, false)
	view.queue_free()

	await _verify_native_context()
	await _verify_dialogue_blocks_battle_keys()
	await _verify_triggered_battle_moment(
		"talk", "Then I will stand aside.", false
	)
	await _verify_triggered_battle_moment(
		"attack", "It did not have to end here.", true
	)
	if failures == 0:
		print("conversation backdrop resolver, presentation, and native context passed")
	root.get_node("PCAudio").request_quit(1 if failures > 0 else 0)


func _verify_steel_and_cedar_routes(resolver, snapshot: Dictionary) -> void:
	var paved: Array = []
	paved.resize(24)
	paved.fill(12)
	var village_features: Array = []
	village_features.resize(24)
	village_features.fill("")
	village_features[7] = "village_house"
	var village_route := {
		"stage_id": "07cb9d097af3a9a1",
		"map_id": "07cb9d097af3a9a1",
		"encounter_id": "4cfd6b6cadf829de",
	}
	var village: Dictionary = resolver.resolve_for_exchange(
		"gate_exchange", snapshot, paved,
		[Vector2i(2, 2), Vector2i(3, 2)], village_features, village_route
	)
	_expect("Gate Village house context selects its exact pack", village.pack_id, "medieval_village")
	_expect("Gate Village loads every ordered layer", village.layer_paths.size(), 4)
	_expect("Gate Village begins with its panorama", String(village.layer_paths[0]).get_file().begins_with("panorama_"), true)
	_expect("Gate Village keeps its transition second", String(village.layer_paths[1]).get_file().begins_with("transition_road_paved_"), true)
	_expect("Gate Village keeps its midground third", String(village.layer_paths[2]).get_file().begins_with("midground_village_"), true)
	_expect("Gate Village keeps its props last", String(village.layer_paths[3]).get_file().begins_with("props_"), true)
	_expect("Gate Village owns its complete floor", float(village.floor_strip_top), 1.0)
	_expect("route identity participates in the stable seed", village.seed_input.contains("07cb9d097af3a9a1|07cb9d097af3a9a1"), true)
	var village_dialogue: Dictionary = resolver.resolve_for_conversation(
		"village_orders", 0, true, snapshot, paved, [101], 0,
		village_features, village_route
	)
	_expect("over-board village dialogue reuses the exact pack", village_dialogue.pack_id, "medieval_village")

	var wrong_route: Dictionary = village_route.duplicate(true)
	wrong_route.map_id = "e5c0ef3904d2b0a3"
	var ambiguous: Dictionary = resolver.resolve_for_exchange(
		"same_materials_elsewhere", snapshot, paved,
		[Vector2i(2, 2), Vector2i(3, 2)], village_features, wrong_route
	)
	_expect("a similar paved map cannot borrow Gate Village", ambiguous.mode, "fallback")
	var no_house: Array = village_features.duplicate()
	no_house.fill("")
	var missing_house: Dictionary = resolver.resolve_for_exchange(
		"gate_without_house", snapshot, paved,
		[Vector2i(2, 2), Vector2i(3, 2)], no_house, village_route
	)
	_expect("Gate Village without exact house context falls back", missing_house.mode, "fallback")
	_verify_orchard_and_watch_routes(resolver, snapshot)

	var castle_features: Array = []
	castle_features.resize(24)
	castle_features.fill("castle_wall")
	castle_features[14] = "castle_floor"
	castle_features[15] = "castle_dais"
	var castle_route := {
		"stage_id": "e5c0ef3904d2b0a3",
		"map_id": "e5c0ef3904d2b0a3",
		"encounter_id": "152f9b70708ceaaa",
	}
	var castle: Dictionary = resolver.resolve_for_exchange(
		"twin_gate_exchange", snapshot, paved,
		[Vector2i(2, 2), Vector2i(3, 2)], castle_features, castle_route
	)
	_expect("walkable Twin Gate cells select the castle pack", castle.pack_id, "medieval_castle")
	_expect("Twin Gate loads every ordered layer", castle.layer_paths.size(), 4)
	_expect("Twin Gate owns its complete floor", float(castle.floor_strip_top), 1.0)
	_expect("Twin Gate records the exact focus features", castle.focus_features, ["castle_floor", "castle_dais"])
	var wall_focus: Array = castle_features.duplicate()
	wall_focus[14] = "castle_wall"
	var blocked_castle: Dictionary = resolver.resolve_for_exchange(
		"blocked_wall", snapshot, paved,
		[Vector2i(2, 2), Vector2i(3, 2)], wall_focus, castle_route
	)
	_expect("a castle wall focus never selects the interior", blocked_castle.mode, "fallback")
	var identity_only: Dictionary = resolver.resolve_for_exchange(
		"featureless_keep", snapshot, paved,
		[Vector2i(2, 2), Vector2i(3, 2)], [], castle_route
	)
	_expect("route identity alone cannot invent castle context", identity_only.mode, "fallback")


func _verify_orchard_and_watch_routes(resolver, snapshot: Dictionary) -> void:
	var orchard_terrain: Array = []
	orchard_terrain.resize(24)
	orchard_terrain.fill(10)
	var orchard_features: Array = []
	orchard_features.resize(24)
	orchard_features.fill("")
	orchard_features[7] = "orchard_tree"
	orchard_features[14] = "orchard_bell"
	var orchard_route := {
		"stage_id": "935b03cf7490233c",
		"map_id": "935b03cf7490233c",
		"encounter_id": "4c67d9e3fd41410e",
	}
	var orchard: Dictionary = resolver.resolve_for_exchange(
		"orchard_exchange", snapshot, orchard_terrain,
		[Vector2i(2, 2), Vector2i(3, 2)], orchard_features, orchard_route
	)
	var orchard_repeat: Dictionary = resolver.resolve_for_exchange(
		"orchard_exchange", snapshot, orchard_terrain,
		[Vector2i(2, 2), Vector2i(3, 2)], orchard_features, orchard_route
	)
	_expect("Bell Orchard exact landmarks select its pack", orchard.pack_id, "medieval_bell_orchard")
	_expect("Bell Orchard selection is stable", orchard_repeat, orchard)
	_expect("Bell Orchard uses one of three stable variants", orchard.variant, orchard.seed % 3)
	_expect("Bell Orchard loads four ordered layers", orchard.layer_paths.size(), 4)
	_expect("Bell Orchard panorama is first", String(orchard.layer_paths[0]).get_file().begins_with("panorama_"), true)
	_expect("Bell Orchard transition is second", String(orchard.layer_paths[1]).get_file().begins_with("transition_farmland_road_"), true)
	_expect("Bell Orchard midground is third", String(orchard.layer_paths[2]).get_file().begins_with("midground_orchard_"), true)
	_expect("Bell Orchard props are last", String(orchard.layer_paths[3]).get_file().begins_with("props_"), true)
	_expect("Bell Orchard owns the complete floor", float(orchard.floor_strip_top), 1.0)
	var orchard_dialogue: Dictionary = resolver.resolve_for_conversation(
		"orchard_orders", 0, true, snapshot, orchard_terrain, [101], 0,
		orchard_features, orchard_route
	)
	_expect("Bell Orchard conversation uses the same pack", orchard_dialogue.pack_id, "medieval_bell_orchard")
	var wrong_orchard_route: Dictionary = orchard_route.duplicate(true)
	wrong_orchard_route.stage_id = "bell_elsewhere"
	_expect(
		"Bell Orchard landmarks on a wrong route fall back",
		resolver.resolve_for_exchange(
			"wrong_orchard", snapshot, orchard_terrain,
			[Vector2i(2, 2)], orchard_features, wrong_orchard_route
		).mode, "fallback"
	)
	var no_orchard_features: Array = orchard_features.duplicate()
	no_orchard_features.fill("")
	_expect(
		"Bell Orchard route without landmarks falls back",
		resolver.resolve_for_exchange(
			"empty_orchard", snapshot, orchard_terrain,
			[Vector2i(2, 2)], no_orchard_features, orchard_route
		).mode, "fallback"
	)

	var watch_terrain: Array = []
	watch_terrain.resize(24)
	watch_terrain.fill(12)
	var watch_features: Array = []
	watch_features.resize(24)
	watch_features.fill("")
	watch_features[7] = "watch_ruin"
	watch_features[14] = "signal_beacon"
	var watch_route := {
		"stage_id": "0079abb4797ff5b4",
		"map_id": "0079abb4797ff5b4",
		"encounter_id": "a91cac5b07854756",
	}
	var watch: Dictionary = resolver.resolve_for_exchange(
		"watch_exchange", snapshot, watch_terrain,
		[Vector2i(2, 2), Vector2i(3, 2)], watch_features, watch_route
	)
	_expect("Cedar Watch exact landmarks select its pack", watch.pack_id, "medieval_cedar_watch")
	_expect("Cedar Watch uses one of three stable variants", watch.variant, watch.seed % 3)
	_expect("Cedar Watch loads four ordered layers", watch.layer_paths.size(), 4)
	_expect("Cedar Watch transition is second", String(watch.layer_paths[1]).get_file().begins_with("transition_paved_ruins_"), true)
	_expect("Cedar Watch midground is third", String(watch.layer_paths[2]).get_file().begins_with("midground_watch_"), true)
	_expect("Cedar Watch owns the complete floor", float(watch.floor_strip_top), 1.0)
	var watch_dialogue: Dictionary = resolver.resolve_for_conversation(
		"watch_orders", 0, true, snapshot, watch_terrain, [101], 0,
		watch_features, watch_route
	)
	_expect("Cedar Watch conversation uses the same pack", watch_dialogue.pack_id, "medieval_cedar_watch")
	var wrong_watch_route: Dictionary = watch_route.duplicate(true)
	wrong_watch_route.map_id = "watch_elsewhere"
	_expect(
		"Cedar Watch landmarks on a wrong route fall back",
		resolver.resolve_for_exchange(
			"wrong_watch", snapshot, watch_terrain,
			[Vector2i(2, 2)], watch_features, wrong_watch_route
		).mode, "fallback"
	)
	var no_watch_features: Array = watch_features.duplicate()
	no_watch_features.fill("")
	_expect(
		"Cedar Watch route without landmarks falls back",
		resolver.resolve_for_exchange(
			"empty_watch", snapshot, watch_terrain,
			[Vector2i(2, 2)], no_watch_features, watch_route
		).mode, "fallback"
	)


func _verify_native_context() -> void:
	var compiler = ClassDB.instantiate("GrandleonProjectCompiler")
	var session = ClassDB.instantiate("GrandleonSession")
	if compiler == null or session == null:
		_fail("native compiler and session bridge must load")
		return
	var source := FileAccess.get_file_as_string(
		"res://content/templates/starter_campaign.json"
	)
	source = source.replace(
		'"forest", "grass", "grass", "road", "road", "grass", "grass", "forest",',
		'"forest", "farmland_orchard_tree", "grass", "road", "road", "grass", "grass", "forest",'
	)
	source = source.replace(
		'      "name": "First Steps",\n      "cast": [',
		'      "name": "First Steps",\n      "backgroundId": "deep_wood",\n      "cast": ['
	)
	source = source.replace(
		'            ],\n            "objectiveIds": ["defeat_all_opponents"],',
		'            ],\n            "moments": [{\n'
		+ '              "id": "opening_words",\n'
		+ '              "when": {"kind": "stageOpens"},\n'
		+ '              "dialogueId": "first_steps_dialogue"\n'
		+ '            }],\n            "objectiveIds": ["defeat_all_opponents"],'
	)
	var compiled: Dictionary = compiler.compile_source_json(source)
	_expect("context fixture compiles", bool(compiled.get("ok", false)), true)
	if not bool(compiled.get("ok", false)):
		_fail("context diagnostics: %s" % compiled.get("diagnostics", []))
		return
	_expect(
		"context fixture starts",
		session.start_package(compiled.package, "first_adventure", 1, "", "en"),
		true
	)
	var saw_story := false
	var saw_board := false
	var saw_route_identity := false
	var saw_terrain_feature := false
	for _frame: int in 360:
		await process_frame
		for event_value: Variant in session.poll():
			var event: Dictionary = event_value
			match String(event.get("type", "")):
				"dialogue":
					_expect("authored backdrop reaches the player", int(event.backdrop), 3)
					if bool(event.get("over_board", false)):
						saw_board = true
					else:
						saw_story = true
				"management":
					if not session.submit_management("proceed"):
						_fail("fixed company must proceed")
				"battle_begins":
					_expect("native battle publishes its stage identity", String(event.get("stage_id", "")), "59fcce0888295cd0")
					_expect("native battle publishes its map identity", String(event.get("map_id", "")), "bc589e9692f4f1c6")
					saw_route_identity = true
					var features: Array = event.get("terrain_features", [])
					var kinds: Array = event.get("terrain", [])
					if features.size() > 1 and kinds.size() > 1:
						_expect("portable orchard identity keeps farmland movement", int(kinds[1]), 10)
						_expect("native bridge exposes the orchard landmark", String(features[1]), "orchard_tree")
						saw_terrain_feature = true
		if saw_story and saw_board and saw_route_identity and saw_terrain_feature:
			break
	session.stop()
	_expect("between-map story is explicitly off-map", saw_story, true)
	_expect("battle moment is explicitly over the board", saw_board, true)
	_expect("battle route identity crosses the native bridge", saw_route_identity, true)
	_expect("battle terrain feature crosses the native bridge", saw_terrain_feature, true)


func _battle_moments_source() -> String:
	var directory: String = get_script().resource_path.get_base_dir()
	return FileAccess.get_file_as_string(directory.path_join("../../../tests/fixtures/source_projects/valid/encounter-moments.json"))


func _verify_dialogue_blocks_battle_keys() -> void:
	var compiler = ClassDB.instantiate("GrandleonProjectCompiler")
	var compiled: Dictionary = compiler.compile_source_json(_battle_moments_source())
	_expect("modal input fixture compiles", compiled.get("ok", false), true)
	if not compiled.get("ok", false): return
	root.get_node("LaunchContext").stage_package(compiled.package, "main", true, 1, "", "", "en")
	var player = load("res://main.tscn").instantiate()
	root.add_child(player)
	var deadline := Time.get_ticks_msec() + 5000
	while Time.get_ticks_msec() < deadline and not (player._dialogue_visible() and not player.snapshot.is_empty()):
		if player._management_visible(): player.session.submit_management("proceed")
		await process_frame
	if player._dialogue_visible() and not player.snapshot.is_empty():
		player.board.finish_stage_overview()
		var cursor: Vector2i = player.seats[0].cursor
		var request: int = player.next_request_id
		_press_player_key(KEY_RIGHT)
		_expect("battle keys cannot move the cursor under dialogue", player.seats[0].cursor, cursor)
		_press_player_key(KEY_Q)
		_expect("unit shortcuts cannot select a unit under dialogue", player.selected_units[0], 0)
		_press_player_key(KEY_F)
		_expect("End Turn cannot issue a battle command under dialogue", player.next_request_id, request)
		_expect("battle shortcuts leave dialogue open", player._dialogue_visible(), true)
		for page in player.dialogue_lines.size():
			if player._dialogue_visible(): _press_player_key(KEY_ENTER)
		_expect("Confirm still closes the dialogue", player._dialogue_visible(), false)
		_press_player_key(KEY_RIGHT)
		_expect("board navigation resumes after the dialogue", player.seats[0].cursor != cursor, true)
	else:
		_fail("the live board and its opening dialogue did not load together")
	player.queue_free()
	await process_frame


func _press_player_key(key: Key) -> void:
	var event := InputEventKey.new()
	event.keycode = key
	event.pressed = true
	root.push_input(event, true)


func _verify_triggered_battle_moment(
	action: String, expected_line: String, make_attack_decisive: bool
) -> void:
	var compiler = ClassDB.instantiate("GrandleonProjectCompiler")
	var session = ClassDB.instantiate("GrandleonSession")
	if compiler == null or session == null:
		_fail("native compiler and session bridge must load for battle moments")
		return
	var source := _battle_moments_source()
	if source.is_empty():
		_fail("battle moment fixture must parse")
		return
	if make_attack_decisive:
		# One accepted attack should exercise the fall occasion. This changes
		# only the test fixture's damage; the event and placement identity still
		# come through the production encounter/session path.
		source = source.replace('"strength": 2', '"strength": 40')
	var compiled: Dictionary = compiler.compile_source_json(source)
	_expect("%s moment fixture compiles" % action, bool(compiled.get("ok", false)), true)
	if not bool(compiled.get("ok", false)):
		_fail("%s moment diagnostics: %s" % [action, compiled.get("diagnostics", [])])
		return
	_expect(
		"%s moment fixture starts" % action,
		session.start_package(compiled.package, "main", 1, "", "en"),
		true
	)
	var actor_id := 0
	var subject_id := 0
	var submitted := false
	var saw_expected := false
	var saw_subject := false
	for _frame: int in 480:
		await process_frame
		for event_value: Variant in session.poll():
			var event: Dictionary = event_value
			match String(event.get("type", "")):
				"management":
					if not session.submit_management("proceed"):
						_fail("%s fixture company must proceed" % action)
				"battle_begins":
					for unit_value: Variant in event.snapshot.get("units", []):
						var unit: Dictionary = unit_value
						if str(unit.get("side", "")) == "first":
							actor_id = int(unit.get("id", 0))
						elif int(unit.get("x", -1)) == 5 and int(unit.get("y", -1)) == 0:
							subject_id = int(unit.get("id", 0))
					if actor_id != 0 and subject_id != 0 and not submitted:
						session.submit_intent(action, actor_id, subject_id)
						submitted = true
				"dialogue":
					for line_value: Variant in event.get("lines", []):
						if str(line_value.get("text", "")) == expected_line:
							saw_expected = true
							saw_subject = int(event.get("subject_unit_id", 0)) == subject_id
							_expect(
								"%s moment is explicitly over the board" % action,
								bool(event.get("over_board", false)), true
							)
		if saw_expected:
			break
	session.stop()
	_expect("%s occasion plays its authored moment" % action, saw_expected, true)
	_expect("%s occasion preserves its placement identity" % action, saw_subject, true)


func _expect(label: String, actual: Variant, expected: Variant) -> void:
	if actual != expected:
		failures += 1
		push_error("%s: expected %s, got %s" % [label, expected, actual])


func _fail(message: String) -> void:
	failures += 1
	push_error(message)

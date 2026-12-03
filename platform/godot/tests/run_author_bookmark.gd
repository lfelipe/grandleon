# SPDX-License-Identifier: MIT
# Replay a disposable Creator battle preview from an exact source revision.
extends SceneTree

var session: RefCounted


func _init() -> void:
	run.call_deferred()


func run() -> void:
	var arguments := OS.get_cmdline_user_args()
	if arguments.size() != 2:
		finish("Pass the project JSON and the bookmark JSON after --.")
		return
	var bookmark: Variant = JSON.parse_string(FileAccess.get_file_as_string(arguments[1]))
	var source_bytes := FileAccess.get_file_as_bytes(arguments[0])
	var source: Variant = JSON.parse_string(source_bytes.get_string_from_utf8())
	if not bookmark is Dictionary or not source is Dictionary or not source.get("campaigns") is Array:
		finish("The project and bookmark must both be JSON objects.")
		return
	var source_hash := HashingContext.new()
	source_hash.start(HashingContext.HASH_SHA256)
	source_hash.update(source_bytes)
	if (source.get("contentRevision") != bookmark.get("revision")
		or source_hash.finish().hex_encode() != bookmark.get("source_sha256", "")):
		finish("The project revision or digest differs from the bookmark.")
		return
	var campaign_id := str(bookmark.get("campaign", ""))
	var entry := str(bookmark.get("entry", ""))
	var seat_count: Variant = bookmark.get("players")
	var commands: Variant = bookmark.get("commands")
	var expected := str(bookmark.get("expected_snapshot", ""))
	if campaign_id.is_empty() or entry.is_empty() or not is_seat(seat_count) or expected.length() != 64:
		finish("The bookmark needs a campaign, battle entry, player count and expected snapshot.")
		return
	if not commands is Array or commands.is_empty() or commands.size() > 256:
		finish("A bookmark supports 1 to 256 battle actions.")
		return
	for command: Variant in commands:
		if (not command is Dictionary or command.get("kind") not in ["move", "wait"]
			or not is_seat(command.get("seat")) or command.seat > seat_count
			or not is_tile(command.get("from"))
			or (command.kind == "move" and (command.size() != 4 or not is_tile(command.get("to"))))
			or (command.kind == "wait" and command.size() != 3)):
			finish("Each action needs a seat, starting tile, and a move destination where applicable.")
			return
	var editor = load("res://scripts/creator/campaign_editor.gd").new()
	editor.project = source
	for campaign: Variant in source.campaigns:
		if campaign is Dictionary and campaign.get("id") == campaign_id:
			editor.campaign = campaign
			break
	var preview: Dictionary = editor._battle_preview_source(entry)
	editor.free()
	if not preview.ok:
		finish(str(preview.message))
		return
	var compiler: Object = ClassDB.instantiate("GrandleonProjectCompiler")
	var compiled: Dictionary = compiler.compile_source_json(preview.source)
	if not compiled.ok:
		finish(JSON.stringify(compiled))
		return
	session = ClassDB.instantiate("GrandleonSession")
	if not session.start_package(compiled.package, campaign_id, int(seat_count), "", "en"):
		finish(session.last_error())
		return
	var next := 0
	var outstanding := 0
	var deadline := Time.get_ticks_msec() + 12000
	while Time.get_ticks_msec() < deadline:
		await process_frame
		for event: Dictionary in session.poll():
			match str(event.type):
				"management":
					session.submit_management("proceed")
				"refused", "session_failed":
					finish(str(event.get("message", event.type)))
					return
				"snapshot":
					var snapshot: Dictionary = event.snapshot
					if outstanding != 0 and int(event.get("request_id", 0)) == outstanding:
						next += 1
						outstanding = 0
					if next == commands.size():
						var state := JSON.stringify(snapshot, "", true).sha256_text()
						if state != expected:
							finish("The final snapshot differs from the bookmark: %s" % state)
							return
						print("AUTHOR_BOOKMARK_PASS name=%s actions=%d state=%s entry=%s" %
							[bookmark.get("name", entry), next, state, entry])
						finish("")
						return
					if outstanding != 0 or snapshot.get("active_side") != "first":
						continue
					var command: Dictionary = commands[next]
					var actor := 0
					for unit: Dictionary in snapshot.units:
						if (unit.side == "first" and unit.get("on_board", false)
							and int(unit.player) == int(command.seat)
							and int(unit.x) == int(command.from[0]) and int(unit.y) == int(command.from[1])):
							actor = int(unit.id)
							break
					if actor == 0:
						finish("The bookmark's actor is missing for action %d." % (next + 1))
						return
					outstanding = next + 1
					var destination: Array = command.to if command.kind == "move" else [0, 0]
					session.submit_intent(str(command.kind), actor, 0, int(destination[0]), int(destination[1]), 0, outstanding)
	finish("The bookmark did not finish within twelve seconds.")


func is_tile(tile: Variant) -> bool:
	if not tile is Array or tile.size() != 2:
		return false
	for coordinate: Variant in tile:
		if (typeof(coordinate) not in [TYPE_INT, TYPE_FLOAT] or coordinate < 0
			or coordinate > 32767 or coordinate != floor(coordinate)):
			return false
	return true


func is_seat(value: Variant) -> bool:
	return typeof(value) in [TYPE_INT, TYPE_FLOAT] and (value == 1 or value == 2)


func finish(error: String) -> void:
	if session != null:
		session.stop()
	if not error.is_empty():
		printerr(error)
	quit(0 if error.is_empty() else 1)

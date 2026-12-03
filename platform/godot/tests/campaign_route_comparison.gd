# SPDX-License-Identifier: MIT
extends SceneTree

var session: RefCounted
var route := ""
var hero := 0
var last_wait_round := -1
var opened := false
var acted := false
var arrivals := 0
var waits := 0
var retries := 0
var battle_hash := ""
var story := ""


func _init() -> void:
	_run.call_deferred()


func _run() -> void:
	var arguments := OS.get_cmdline_user_args()
	if arguments.size() != 3:
		_finish("expected the package, save directory and route")
		return
	route = arguments[2]
	session = ClassDB.instantiate("GrandleonSession")
	if not session.start_package(FileAccess.get_file_as_bytes(arguments[0]), "main", 1, arguments[1], "en"):
		_finish(session.last_error())
		return
	var deadline := Time.get_ticks_msec() + 15000
	while Time.get_ticks_msec() < deadline:
		await process_frame
		for event: Dictionary in session.poll():
			match str(event.type):
				"management":
					session.submit_management("proceed")
				"deployment_begins":
					for unit: Dictionary in event.snapshot.units:
						if unit.side == "first":
							hero = int(unit.id)
							break
					session.submit_intent("deploy", hero, 0, 0, 2)
				"snapshot":
					_handle_snapshot(event.snapshot)
				"battle_retry":
					retries += 1
					acted = false
					session.submit_intent("retry_battle")
				"presentation":
					for action: Dictionary in event.events:
						if action.kind == "unit_arrived":
							arrivals += 1
						if action.kind == "unit_waited" and int(action.unit_id) == hero:
							waits += 1
				"dialogue":
					for line: Dictionary in event.lines:
						story += str(line.text) + "\n"
				"battle_ended":
					battle_hash = "%016x" % int(event.canonical_hash)
				"campaign_ended":
					if battle_hash.is_empty() or event.lost or not _matches_route():
						_finish("unexpected outcome for %s: arrivals=%d waits=%d retries=%d story=%s" %
							[route, arrivals, waits, retries, story])
					else:
						print("CAMPAIGN_ROUTE_PASS route=%s hash=%s" % [route, battle_hash])
						_finish("")
					return
				"refused", "session_failed":
					_finish(str(event.get("message", event.type)))
					return
	_finish("timed out while playing the route")


func _handle_snapshot(snapshot: Dictionary) -> void:
	if route != "waves":
		if acted or snapshot.active_side != "first":
			return
		var target := 0
		for unit: Dictionary in snapshot.units:
			if unit.side == "first" and int(unit.health) > 0:
				hero = int(unit.id)
			elif unit.side == "second":
				target = int(unit.id)
		if hero == 0:
			return
		acted = true
		if route == "retry":
			if retries == 0:
				session.submit_intent("wait", hero)
			else:
				session.submit_intent("move", hero, 0, 0, 2)
		else:
			var reply := 1 if route == "trail" else 2
			session.submit_intent("talk", hero, target, 0, 0, reply)
		return
	if snapshot.get("deploying", false):
		if not opened:
			for unit: Dictionary in snapshot.units:
				if int(unit.id) == hero and int(unit.y) == 2:
					opened = true
					session.submit_intent("begin")
					break
		return
	var round := int(snapshot.round)
	if opened and snapshot.active_side == "first" and round > last_wait_round:
		last_wait_round = round
		session.submit_intent("wait", hero)


func _matches_route() -> bool:
	match route:
		"waves":
			return arrivals == 2 and waits == 7 and retries == 0
		"retry":
			return arrivals == 0 and waits == 1 and retries == 1
		"trail":
			return story.contains("The marshal takes the trail.") and story.contains("New Guide leads the way home.")
		"camp":
			return story.contains("The marshal waits at camp.") and not story.contains("New Guide")
	return false


func _finish(error: String) -> void:
	if session != null:
		session.stop()
	if not error.is_empty():
		push_error(error)
	quit(0 if error.is_empty() else 1)

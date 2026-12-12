# SPDX-License-Identifier: MIT
extends SceneTree

var session
var phase := 0
var resumed_manual := false
var deadline_msec := 0
var finished := false
var package: PackedByteArray
var save_root := ""
var member_id := 0
var item_id := 0
var numbered_save := PackedByteArray()
var automatic_save := PackedByteArray()


func _initialize() -> void:
	package = FileAccess.get_file_as_bytes("res://game.gpk")
	save_root = ProjectSettings.globalize_path("user://checkpoint-slot-smoke-%d" % Time.get_ticks_usec())
	deadline_msec = Time.get_ticks_msec() + 30000
	_open.call_deferred()


func _open() -> void:
	session = load("res://scripts/local_campaign.gd").new()
	var slots: Array = session.checkpoint_slots()
	if slots.size() != 3:
		_fail("native session did not publish three checkpoint slots")
		return
	if not session.start_package(package, "muster_road", 1, save_root, "en"):
		_fail("campaign could not start: " + String(session.last_error()))


func _process(_delta: float) -> bool:
	if finished:
		return true
	if Time.get_ticks_msec() >= deadline_msec:
		_fail("checkpoint slot smoke timed out")
		return true
	if session == null:
		return false
	for event: Dictionary in session.poll():
		match String(event.get("type", "")):
			"campaign_begun":
				if phase >= 2:
					resumed_manual = bool(event.get("resumed", false))
			"management":
				_handle_management(event.get("company", {}))
				if session == null: break
			"session_failed":
				_fail("campaign session failed: " + String(event.get("message", "unknown")))
	return false


func _handle_management(company: Dictionary) -> void:
	if phase == 0:
		if session.checkpoint_save_ready():
			_fail("a fresh campaign claimed an unwritten checkpoint")
			return
		var roster: Array = company.get("roster", [])
		if roster.is_empty() or roster[0].get("carried", []).is_empty():
			_fail("test campaign had no carried item to commit")
			return
		phase = 1
		member_id = int(roster[0].get("member_id", 0))
		item_id = int(roster[0].get("carried", [])[0].get("id", 0))
		if not session.submit_management("take", member_id, item_id, 0):
			_fail("management checkpoint gesture was refused")
	elif phase == 1:
		if not session.checkpoint_save_ready():
			_fail("committed between-battle progress was not saveable")
			return
		if not session.save_checkpoint(1):
			_fail("manual checkpoint could not be saved: " + String(session.last_error()))
			return
		var first := _slot(1)
		if not bool(first.get("exists", false)) or bool(first.get("active", false)):
			_fail("saved checkpoint did not remain an independent copy")
			return
		numbered_save = session.native.campaign_checkpoint_bytes()
		phase = 2
		if not session.submit_management("give", member_id, item_id):
			_fail("could not create different progress in the autosave")
	elif phase == 2:
		automatic_save = session.native.campaign_checkpoint_bytes()
		if automatic_save.is_empty() or numbered_save.is_empty() or automatic_save == numbered_save:
			_fail("autosave and checkpoint need different committed progress")
			return
		phase = 3
		if not session.load_checkpoint(1):
			_fail("manual checkpoint could not be loaded: " + String(session.last_error()))
	elif phase >= 3:
		if not resumed_manual:
			_fail("manual checkpoint did not resume its campaign")
			return
		var first := _slot(1)
		if not bool(first.get("exists", false)) or not bool(first.get("active", false)):
			_fail("loaded checkpoint was not marked current")
			return
		if session.native.campaign_checkpoint_bytes(0) != automatic_save or session.native.campaign_checkpoint_bytes() != numbered_save:
			_fail("numbered checkpoint recovery changed the autosave or resumed the wrong progress")
			return
		if phase == 3:
			var journal: Dictionary = session.checkpoints.read(0)
			if journal.get("native_slot") != 1:
				_fail("the recovery journal did not record the active numbered checkpoint")
				return
			_reopen()
			return
		if phase == 4:
			var journal: Dictionary = session.checkpoints.read(0)
			session.stop()
			if not session.checkpoints.write(0, journal.base, journal.commands, journal.snapshot):
				_fail("could not create a legacy journal with no slot metadata")
				return
			_reopen()
			return
		if not session.checkpoint_save_ready() or not session.save_checkpoint(2):
			_fail("loaded checkpoint could not be copied to another slot")
			return
		if not bool(_slot(2).get("exists", false)):
			_fail("second checkpoint copy was not published")
			return
		if session.load_checkpoint(3):
			_fail("empty checkpoint slot unexpectedly loaded")
			return
		if session.save_checkpoint(4):
			_fail("out-of-range checkpoint slot unexpectedly saved")
			return
		finished = true
		session.stop()
		print("checkpoint slot integration smoke passed, including restart and legacy recovery")
		quit()


func _reopen() -> void:
	session.stop()
	session = null
	resumed_manual = false
	phase += 1
	_open.call_deferred()


func _slot(index: int) -> Dictionary:
	for entry: Dictionary in session.checkpoint_slots():
		if int(entry.get("index", 0)) == index:
			return entry
	return {}


func _fail(message: String) -> void:
	finished = true
	if session != null:
		session.stop()
	push_error(message)
	quit(2)

# SPDX-License-Identifier: MIT
extends RefCounted

const CAPACITY := 40
const ROWS_PER_PAGE := 6

var page := 0
var _entries: Array[Dictionary] = []
var _rows: Array[Label] = []
var _paging: HBoxContainer
var _newer: Button
var _older: Button
var _back: Button
var _translate: Callable


func create_controls(
	container: VBoxContainer, make_label: Callable, make_button: Callable,
	translate: Callable, go_back: Callable
) -> void:
	_translate = translate
	for _index in ROWS_PER_PAGE:
		var row: Label = make_label.call("", 22, Color("e7eff7"))
		row.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
		container.add_child(row)
		_rows.append(row)

	_paging = HBoxContainer.new()
	_paging.add_theme_constant_override("separation", 12)
	container.add_child(_paging)
	_newer = make_button.call("")
	_older = make_button.call("")
	for button in [_newer, _older]:
		button.custom_minimum_size.x = 0
		button.size_flags_horizontal = Control.SIZE_EXPAND_FILL
		_paging.add_child(button)
	_newer.pressed.connect(_step.bind(-1))
	_older.pressed.connect(_step.bind(1))
	_back = make_button.call("")
	_back.pressed.connect(go_back)
	container.add_child(_back)


func clear() -> void:
	_entries.clear()
	page = 0
	refresh()


func record(events: Array, find_unit: Callable, visible: Callable, round_number := 0) -> void:
	for event: Dictionary in events:
		var kind := String(event.get("kind", ""))
		if kind not in ["unit_damaged", "unit_restored", "attack_missed", "unit_defeated"]:
			continue
		var source_id := int(event.get("related_unit_id", 0))
		# Resolve names and cells before the command publishes its new snapshot.
		var target_id := int(event.get("unit_id", 0))
		var target: Dictionary = find_unit.call(target_id)
		if target.is_empty():
			continue
		if not visible.call(Vector2i(target.x, target.y)):
			continue
		if not visible.call(Vector2i(int(event.get("x", target.x)), int(event.get("y", target.y)))):
			continue
		var unnamed: String = _translate.call("player.unit.unnamed") if _translate.is_valid() else "???"
		var source_name := ""
		if source_id != 0:
			var source: Dictionary = find_unit.call(source_id)
			if not source.is_empty() and visible.call(Vector2i(source.x, source.y)):
				source_name = str(source.get("name", ""))
			elif kind in ["unit_damaged", "attack_missed"]:
				source_name = unnamed
			else:
				continue
		elif kind == "unit_defeated":
			source_name = ""
		elif kind in ["unit_damaged", "attack_missed"]:
			source_name = unnamed
		else:
			continue
		var amount := int(event.get("amount", 0))
		_entries.append({
			"source_id": source_id, "target_id": target_id,
			"kind": kind, "source": source_name, "target": str(target.get("name", "")),
			"amount": amount, "loss": int(event.get("hp_lost", amount)),
			"round": round_number,
		})
		if _entries.size() > CAPACITY:
			_entries.pop_front()


func refresh_names(units: Array) -> void:
	var names := {}
	for unit: Dictionary in units:
		names[int(unit.id)] = str(unit.get("name", ""))
	for entry: Dictionary in _entries:
		# A projected snapshot can omit a previously visible combatant.
		entry.source = names.get(entry.source_id, entry.source)
		entry.target = names.get(entry.target_id, entry.target)


func refresh() -> void:
	if _rows.is_empty():
		return
	var empty := _entries.is_empty()
	for index in ROWS_PER_PAGE:
		var row := _rows[index]
		var entry := _entries.size() - 1 - page * ROWS_PER_PAGE - index
		row.visible = entry >= 0 or (index == 0 and empty)
		if entry >= 0:
			row.text = _describe(_entries[entry])
		elif row.visible:
			row.text = _translate.call("player.history.empty")
		else:
			row.text = ""
	_newer.text = _translate.call("player.history.newer")
	_older.text = _translate.call("player.history.older")
	_back.text = _translate.call("player.session.back")
	_newer.disabled = page == 0
	_older.disabled = (page + 1) * ROWS_PER_PAGE >= _entries.size()
	_paging.visible = _entries.size() > ROWS_PER_PAGE


func _step(direction: int) -> void:
	page += direction
	refresh()
	if direction > 0 and _older.disabled:
		_newer.grab_focus()
	elif direction < 0 and _newer.disabled:
		_older.grab_focus()


func _describe(entry: Dictionary) -> String:
	var source: String = entry.source
	var target: String = entry.target
	if source.is_empty() and entry.kind != "unit_defeated": source = _translate.call("player.unit.unnamed")
	if target.is_empty(): target = _translate.call("player.unit.unnamed")
	var prefix := ("R%d · " % int(entry.get("round", 0))) if int(entry.get("round", 0)) > 0 else ""
	if entry.kind == "unit_defeated":
		return "%s%s — %s" % [prefix, target, _translate.call("player.cinematic.defeated")]
	var result: String
	match entry.kind:
		"unit_damaged":
			result = _translate.call("player.history.strike", {"amount": entry.amount, "loss": entry.loss})
		"unit_restored":
			result = _translate.call("player.history.restored", {"amount": entry.amount})
		_:
			result = _translate.call("player.cinematic.miss")
	return "%s%s → %s\n%s" % [prefix, source, target, result]

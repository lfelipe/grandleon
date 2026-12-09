# SPDX-License-Identifier: MIT
class_name GrandleonVisualVisibility
extends RefCounted

# Adapts authored room reveal and the native player's sight to drawing opacity.

var width := 0
var height := 0
var reveal_radius := 2
var source := "none"
var _native_sight: Array = []
var _hidden: Dictionary = {}
var _explored: Dictionary = {}
var _progress: Dictionary = {}
var _reveal_delay: Dictionary = {}
const CELL_DELAY_SECONDS := 0.055


static func remember_exploration(visited: Dictionary, event: Dictionary, snapshot: Dictionary) -> void:
	match event.get("type", ""):
		"battle_visual_visibility":
			for position: Dictionary in event.get("recovered_positions", []):
				_visit(visited, position)
		"snapshot", "battle_begins", "deployment_begins":
			for unit: Dictionary in snapshot.get("units", []):
				if unit.get("side") == "first" and unit.get("on_board", false):
					_visit(visited, unit)
		"presentation":
			for motion: Dictionary in event.get("events", []):
				if motion.get("kind") != "unit_moved":
					continue
				for unit: Dictionary in snapshot.get("units", []):
					if unit.id != motion.get("unit_id") or unit.side != "first":
						continue
					for cell: Dictionary in motion.get("route", []):
						_visit(visited, cell)
					break


static func _visit(visited: Dictionary, cell: Dictionary) -> void:
	var position := Vector2i(int(cell.x), int(cell.y))
	visited[position] = {"x": position.x, "y": position.y}


func configure(
	value: Dictionary, terrain_features: Array, new_width: int, new_height: int,
	allow_legacy_castle := false, native_sight: Array = []
) -> void:
	width = maxi(0, new_width)
	height = maxi(0, new_height)
	reveal_radius = clampi(int(value.get("reveal_radius", 2)), 0, 8)
	source = "authored" if not value.get("hidden_cells", []).is_empty() else "none"
	_hidden.clear()
	_explored.clear()
	_progress.clear()
	_reveal_delay.clear()
	_native_sight = native_sight
	if uses_native_sight():
		source = "native"
		return
	for cell_value: Variant in value.get("hidden_cells", []):
		var index := int(cell_value)
		if index >= 0 and index < width * height:
			_hidden[index] = true
	if _hidden.is_empty() and allow_legacy_castle:
		# Backward compatibility for the one pre-authored Twin Gate map. New
		# projects use the portable record above; no terrain name is a general
		# visibility rule.
		for index in mini(width * height, terrain_features.size()):
			if str(terrain_features[index]) in [
				"castle_door", "castle_floor", "castle_dais"
			]:
				_hidden[index] = true
		if not _hidden.is_empty():
			source = "legacy_castle"
			reveal_radius = 2
	for index: int in _hidden:
		_progress[index] = 0.0

	# Recovery supplies positions reconstructed by the native replay.
	reveal_from_positions(value.get("recovered_positions", []))
	advance(1.0)


func reveal_from_positions(positions: Array) -> bool:
	if uses_native_sight():
		return false
	var changed := false
	for value: Variant in positions:
		if not value is Dictionary:
			continue
		var unit: Dictionary = value
		if not bool(unit.get("on_board", true)) or str(unit.get("side", "first")) != "first":
			continue
		var x := roundi(float(unit.get("x", -1)))
		var y := roundi(float(unit.get("y", -1)))
		if x < 0 or y < 0 or x >= width or y >= height:
			continue
		var origin := y * width + x
		if not _hidden.has(origin):
			continue
		for index: int in _hidden:
			var cell := Vector2i(index % width, index / width)
			var distance := absi(cell.x - x) + absi(cell.y - y)
			if distance <= reveal_radius:
				var delay := distance * CELL_DELAY_SECONDS
				if not _explored.has(index):
					_explored[index] = true
					_reveal_delay[index] = delay
					changed = true
				elif _reveal_delay.has(index):
					_reveal_delay[index] = minf(float(_reveal_delay[index]), delay)
	return changed


func carry_exploration_from(previous: GrandleonVisualVisibility) -> void:
	if uses_native_sight() or previous == null or width != previous.width or height != previous.height:
		return
	for index: int in previous._explored:
		if not _hidden.has(index):
			continue
		_explored[index] = true
		_progress[index] = previous._progress[index]
		_reveal_delay.erase(index)
		if previous._reveal_delay.has(index):
			_reveal_delay[index] = previous._reveal_delay[index]


func advance(delta: float, animated := true) -> bool:
	var changed := false
	for index: int in _hidden:
		var before := float(_progress.get(index, 0.0))
		var target := 1.0 if _explored.has(index) else 0.0
		var elapsed := maxf(delta, 0.0)
		if _reveal_delay.has(index):
			var wait := float(_reveal_delay[index])
			if animated and elapsed < wait:
				_reveal_delay[index] = wait - elapsed
				continue
			elapsed = maxf(0.0, elapsed - wait)
			_reveal_delay.erase(index)
		var after := move_toward(before, target, elapsed * 2.4) if animated else target
		if not is_equal_approx(before, after):
			_progress[index] = after
			changed = true
	return changed


func visibility_at(index: int) -> float:
	if uses_native_sight():
		if index < 0 or index >= _native_sight.size():
			return 0.0
		match int(_native_sight[index]):
			2: return 1.0
			1: return 0.42
			_: return 0.0
	return float(_progress.get(index, 1.0)) if _hidden.has(index) else 1.0


func uses_native_sight() -> bool:
	return not _native_sight.is_empty()


func is_unseen(index: int) -> bool:
	return uses_native_sight() and visibility_at(index) == 0.0


func cell_is_visible(cell: Vector2i) -> bool:
	if width <= 0 or height <= 0 or not Rect2i(0, 0, width, height).has_point(cell):
		return false
	return visibility_at(cell.y * width + cell.x) > (0.5 if uses_native_sight() else 0.01)


func is_covered(index: int) -> bool:
	if uses_native_sight():
		return visibility_at(index) < 1.0
	return _hidden.has(index)


func hidden_cells() -> Array[int]:
	var result: Array[int] = []
	if uses_native_sight():
		for index in _native_sight.size():
			if is_covered(index):
				result.append(index)
		return result
	for index: int in _hidden:
		result.append(index)
	result.sort()
	return result


func presentation_state() -> Dictionary:
	if uses_native_sight():
		var unseen := _native_sight.count(0)
		var visible := _native_sight.count(2)
		return {
			"source": source, "hidden_count": _native_sight.size() - visible,
			"explored_count": _native_sight.size() - unseen,
			"progress": float(visible) / float(_native_sight.size()),
			"gameplay_effect": true,
		}
	var explored := 0
	var progress_total := 0.0
	for index: int in _hidden:
		if _explored.has(index):
			explored += 1
		progress_total += float(_progress.get(index, 0.0))
	return {
		"source": source,
		"reveal_radius": reveal_radius,
		"hidden_count": _hidden.size(),
		"explored_count": explored,
		"progress": progress_total / float(_hidden.size()) if not _hidden.is_empty() else 1.0,
		"gameplay_effect": false,
	}

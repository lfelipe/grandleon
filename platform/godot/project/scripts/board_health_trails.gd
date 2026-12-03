# SPDX-License-Identifier: MIT
extends RefCounted

const DURATION_MSEC := 480
var enabled := true
var _health := {}
var active := {}


func clear() -> void:
	_health.clear()
	active.clear()


func observe(units: Array, now: int) -> void:
	var next := {}
	for unit: Dictionary in units:
		if not unit.get("on_board", false): continue
		var id := int(unit.id)
		var hp := int(unit.get("health", 0))
		var previous := int(_health.get(id, hp))
		if enabled and hp < previous:
			active[id] = {"from": maxf(previous, shown(id, now)), "to": hp, "start": now, "unit": unit}
		elif hp > previous or not enabled:
			active.erase(id)
		elif active.has(id):
			active[id].unit = unit
		next[id] = hp
	for id: Variant in active.keys():
		if not next.has(id): active.erase(id)
	_health = next


func shown(id: int, now: int) -> float:
	if not enabled or not active.has(id): return 0.0
	var trail: Dictionary = active[id]
	var progress := clampf(float(now - int(trail.start)) / DURATION_MSEC, 0.0, 1.0)
	if progress >= 1.0:
		active.erase(id)
		return 0.0
	return lerpf(float(trail.from), float(trail.to), progress)

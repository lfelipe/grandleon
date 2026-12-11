# SPDX-License-Identifier: MIT
# Recognizes real screen events without submitting gameplay on press/drag.
extends RefCounted
var drag_threshold := 24.0
var _points: Dictionary = {}
var _pinch_ids: Array[int] = []
var _origin := Vector2.ZERO
var _last := Vector2.ZERO
var _dragged := false
var _multiple := false
var _pinch := Vector2.ZERO
var _midpoint := Vector2.ZERO
var _started := 0
var _long_pressed := false
var _velocity := Vector2.ZERO
var _last_drag := 0

func reset() -> void:
	_points.clear()
	_pinch_ids.clear()
	_dragged = false
	_multiple = false
	_pinch = Vector2.ZERO
	_velocity = Vector2.ZERO
	_long_pressed = false

func tracks(index: int) -> bool:
	return _points.has(index)

func is_transforming() -> bool:
	return _multiple

func long_press_progress(now := Time.get_ticks_msec()) -> float:
	if _points.size() != 1 or _dragged or _multiple or _long_pressed:
		return 0.0
	var held := now - _started
	if held < 120:
		return 0.0
	return clampf(float(held - 120) / 280.0, 0.0, 1.0)

func press_position() -> Vector2:
	return _last

func inspect(now := Time.get_ticks_msec()) -> Dictionary:
	if _points.size() == 1 and not _dragged and not _multiple and not _long_pressed and now - _started >= 400:
		_long_pressed = true
		return {"kind": "long_press", "position": _last}
	return {}

func handle(event: InputEvent, now := Time.get_ticks_msec()) -> Dictionary:
	if event is InputEventScreenTouch:
		if event.pressed:
			if _points.is_empty():
				_origin = event.position
				_last = event.position
				_dragged = false
				_multiple = false
				_long_pressed = false
				_started = now
				_last_drag = now
				_velocity = Vector2.ZERO
			_points[event.index] = event.position
			if _points.size() > 1:
				_multiple = true
				_velocity = Vector2.ZERO
				_rebind_pinch_ids()
				_sample_pinch()
			return {}
		if not _points.has(event.index):
			return {}
		_points.erase(event.index)
		var tap: bool = not event.canceled and not _dragged and not _multiple and not _long_pressed and event.position.distance_to(_origin) < drag_threshold
		var fling: bool = _points.is_empty() and not event.canceled and _dragged and not _multiple and not _long_pressed and now - _last_drag < 90
		var velocity := _velocity
		var duration := now - _started
		if _points.is_empty():
			reset()
		elif _points.size() == 1:
			_pinch_ids.clear()
			_last = _points.values()[0]
			_velocity = Vector2.ZERO
		else:
			_rebind_pinch_ids()
			_sample_pinch()
		if tap:
			return {"kind": "long_press" if duration >= 400 else "tap", "position": event.position,
				"duration": duration}
		return {"kind": "fling", "velocity": velocity} if fling else {}
	if event is InputEventScreenDrag and _points.has(event.index):
		_points[event.index] = event.position
		if _points.size() > 1:
			if _pinch_ids.size() != 2 or not _points.has(_pinch_ids[0]) or not _points.has(_pinch_ids[1]):
				_rebind_pinch_ids()
				_sample_pinch()
				return {}
			var before := _pinch
			var center := _midpoint
			_sample_pinch()
			var valid := before.length() > 1.0 and _pinch.length() > 1.0
			return {"kind": "transform", "factor": _pinch.length() / before.length() if valid else 1.0,
				"center": _midpoint, "pan": _midpoint - center, "angle": before.angle_to(_pinch) if valid else 0.0}
		if _long_pressed:
			_last = event.position
			return {}
		var delta: Vector2 = event.position - _last
		_last = event.position
		if not _multiple:
			_dragged = _dragged or event.position.distance_to(_origin) >= drag_threshold
			_velocity = _velocity.lerp(delta * (1000.0 / float(maxi(8, now - _last_drag))), 0.45).limit_length(3000.0)
			_last_drag = now
		if _dragged or _multiple:
			return {"kind": "pan", "delta": delta}
	return {}

func _rebind_pinch_ids() -> void:
	var keys := _points.keys()
	keys.sort()
	_pinch_ids = [int(keys[0]), int(keys[1])]

func _sample_pinch() -> void:
	if _pinch_ids.size() < 2 or not _points.has(_pinch_ids[0]) or not _points.has(_pinch_ids[1]):
		_rebind_pinch_ids()
	var a := Vector2(_points[_pinch_ids[0]])
	var b := Vector2(_points[_pinch_ids[1]])
	_pinch = b - a
	_midpoint = (a + b) * 0.5

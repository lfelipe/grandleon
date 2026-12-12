# SPDX-License-Identifier: MIT
class_name GrandleonFrameTiming
extends RefCounted

const WINDOW_SECONDS := 5.0
const READY_SECONDS := 1.0
const MAX_FRAME_SECONDS := 1.0

var _samples: Array[float] = []
var _head := 0
var _sample_seconds := 0.0


func sample(delta: float) -> void:
	if delta <= 0.0 or is_nan(delta) or is_inf(delta):
		return
	var bounded := minf(delta, MAX_FRAME_SECONDS)
	_samples.append(bounded)
	_sample_seconds += bounded
	while _samples.size() - _head > 1 and _sample_seconds > WINDOW_SECONDS:
		_sample_seconds = maxf(0.0, _sample_seconds - _samples[_head])
		_head += 1
	if _head >= 128 and _head * 2 >= _samples.size():
		_samples = _samples.slice(_head)
		_head = 0
		var recomputed := 0.0
		for s: float in _samples:
			recomputed += s
		_sample_seconds = recomputed


func metrics() -> Dictionary:
	var count := _samples.size() - _head
	if count <= 0 or _sample_seconds <= 0.0:
		return {
			"ready": false,
			"fps": 0.0,
			"p95_msec": 0.0,
			"peak_msec": 0.0,
			"sample_seconds": 0.0,
			"sample_count": 0,
		}
	var ordered := _samples.slice(_head)
	ordered.sort()
	var p95_index := clampi(ceili(float(ordered.size()) * 0.95) - 1, 0, ordered.size() - 1)
	return {
		"ready": _sample_seconds >= READY_SECONDS,
		"fps": float(count) / _sample_seconds,
		"p95_msec": ordered[p95_index] * 1000.0,
		"peak_msec": ordered[-1] * 1000.0,
		"sample_seconds": _sample_seconds,
		"sample_count": count,
	}


func reset() -> void:
	_samples.clear()
	_head = 0
	_sample_seconds = 0.0

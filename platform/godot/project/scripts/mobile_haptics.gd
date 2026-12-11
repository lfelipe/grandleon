# SPDX-License-Identifier: MIT
extends RefCounted

static func cue(kind: String, device := -1) -> void:
	if not RenderQuality.haptics:
		return
	var duration: int = {"select": 12, "confirm": 20, "impact": 35, "refuse": 10}.get(kind, 0)
	if duration <= 0:
		return
	if OS.has_feature("android"):
		Input.vibrate_handheld(duration)
	if device >= 0 and kind in ["impact", "refuse"]:
		var pad_duration := 0.095 if kind == "impact" else 0.055
		Input.start_joy_vibration(device, 0.32, 0.58 if kind == "impact" else 0.0, pad_duration)
